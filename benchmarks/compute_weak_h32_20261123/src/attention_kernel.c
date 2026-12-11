#include "bench_kernel.h"

#define SEQUENCE_LENGTH 64ULL
#define QUERIES_PER_HOST 32ULL
/* Weak query scaling: Q=32*H, fixed K/V length=64 and dimension=64.
 * Only local queries are stored/initialized; original global index pattern
 * is retained, so H2 matches the original Attention64x64 checksum. */
#define HEAD_DIMENSION 64ULL
#define SCORE_SCALE 0.125f
#define OUTPUT_SCALE 1000000.0f

static float query[QUERIES_PER_HOST * HEAD_DIMENSION];
static float key[SEQUENCE_LENGTH * HEAD_DIMENSION];
static float value[SEQUENCE_LENGTH * HEAD_DIMENSION];

void bench_shard_range(uint64_t shard_id, uint64_t total_shards,
                       uint64_t *begin, uint64_t *end)
{
    (void)total_shards;
    *begin = QUERIES_PER_HOST * shard_id;
    *end = QUERIES_PER_HOST * (shard_id + 1ULL);
}

static void initialize_tensors(uint64_t query_begin)
{
    for (uint64_t index = 0; index < QUERIES_PER_HOST * HEAD_DIMENSION; ++index) {
        const uint64_t global_index = query_begin * HEAD_DIMENSION + index;
        const int q_raw = (int)((global_index * 17ULL + 3ULL) % 31ULL) - 15;
        query[index] = (float)q_raw / 32.0f;
    }
    for (uint64_t index = 0;
         index < SEQUENCE_LENGTH * HEAD_DIMENSION; ++index) {
        const int k_raw =
            (int)((index * 13ULL + 5ULL) % 29ULL) - 14;
        const int v_raw =
            (int)((index * 11ULL + 7ULL) % 27ULL) - 13;
        key[index] = (float)k_raw / 32.0f;
        value[index] = (float)v_raw / 32.0f;
    }
}

/* Freestanding exp approximation for the non-positive, max-shifted softmax
 * domain.  (1 + x/256)^256 preserves the exponential shape without libm and
 * executes identically from the one common kernel object in both frameworks. */
static float exp_negative(float input)
{
    if (input < -8.0f) { input = -8.0f; }
    if (input > 0.0f) { input = 0.0f; }
    float result = 1.0f + input * (1.0f / 256.0f);
    for (int iteration = 0; iteration < 8; ++iteration) {
        result *= result;
    }
    return result;
}

__attribute__((noinline))
uint64_t bench_compute_shard(uint64_t shard_id, uint64_t total_shards)
{
    uint64_t query_begin = 0;
    uint64_t query_end = 0;
    bench_shard_range(shard_id, total_shards, &query_begin, &query_end);
    initialize_tensors(query_begin);

    uint64_t partial = 0;
    for (uint64_t query_token = query_begin;
         query_token < query_end; ++query_token) {
        float probabilities[SEQUENCE_LENGTH];
        float maximum = -1000000.0f;

        for (uint64_t key_token = 0;
             key_token < SEQUENCE_LENGTH; ++key_token) {
            float dot = 0.0f;
            for (uint64_t dimension = 0;
                 dimension < HEAD_DIMENSION; ++dimension) {
                dot += query[(query_token - query_begin) * HEAD_DIMENSION + dimension]
                       * key[key_token * HEAD_DIMENSION + dimension];
            }
            const float score = dot * SCORE_SCALE;
            probabilities[key_token] = score;
            if (score > maximum) { maximum = score; }
        }

        float denominator = 0.0f;
        for (uint64_t key_token = 0;
             key_token < SEQUENCE_LENGTH; ++key_token) {
            const float exponent =
                exp_negative(probabilities[key_token] - maximum);
            probabilities[key_token] = exponent;
            denominator += exponent;
        }
        const float inverse_denominator = 1.0f / denominator;

        for (uint64_t dimension = 0;
             dimension < HEAD_DIMENSION; ++dimension) {
            float context = 0.0f;
            for (uint64_t key_token = 0;
                 key_token < SEQUENCE_LENGTH; ++key_token) {
                context += probabilities[key_token]
                           * value[key_token * HEAD_DIMENSION + dimension];
            }
            context *= inverse_denominator;
            partial += (uint64_t)((context + 1.0f) * OUTPUT_SCALE + 0.5f);
        }
    }
    return partial;
}

