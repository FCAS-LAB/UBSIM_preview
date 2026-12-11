#include "bench_kernel.h"

/* Weak-scaling variant: every host normalizes 64 tokens. */
#define TOKENS 64ULL
#define HIDDEN_DIM 4096ULL
#define OUTPUT_SCALE 1000000.0f
#define RMS_EPSILON 0.00001f

static float input[TOKENS * HIDDEN_DIM];
static float weight[HIDDEN_DIM];

void bench_shard_range(uint64_t shard_id, uint64_t total_shards,
                       uint64_t *begin, uint64_t *end)
{
    (void)total_shards;
    *begin = TOKENS * shard_id;
    *end = TOKENS * (shard_id + 1ULL);
}

static void initialize_tensors(void)
{
    for (uint64_t index = 0; index < TOKENS * HIDDEN_DIM; ++index)
        input[index] = (float)(((index * 17ULL) % 31ULL) + 1ULL) / 32.0f;
    for (uint64_t feature = 0; feature < HIDDEN_DIM; ++feature)
        weight[feature] = (float)(((feature * 13ULL) % 17ULL) + 16ULL) / 32.0f;
}

static float inverse_sqrt(float value)
{
    union { float f; uint32_t i; } estimate;
    const float half = 0.5f * value;
    estimate.f = value;
    estimate.i = 0x5f375a86U - (estimate.i >> 1);
    float result = estimate.f;
    for (int iteration = 0; iteration < 3; ++iteration)
        result = result * (1.5f - half * result * result);
    return result;
}

__attribute__((noinline))
uint64_t bench_compute_shard(uint64_t shard_id, uint64_t total_shards)
{
    (void)shard_id;
    (void)total_shards;
    initialize_tensors();
    uint64_t partial = 0;
    for (uint64_t token = 0; token < TOKENS; ++token) {
        float sum_squares = 0.0f;
        for (uint64_t feature = 0; feature < HIDDEN_DIM; ++feature) {
            const float value = input[token * HIDDEN_DIM + feature];
            sum_squares += value * value;
        }
        const float mean_square = sum_squares / (float)HIDDEN_DIM;
        const float inv_rms = inverse_sqrt(mean_square + RMS_EPSILON);
        for (uint64_t feature = 0; feature < HIDDEN_DIM; ++feature) {
            const float normalized = input[token * HIDDEN_DIM + feature]
                * inv_rms * weight[feature];
            partial += (uint64_t)(normalized * OUTPUT_SCALE + 0.5f);
        }
    }
    return partial;
}
