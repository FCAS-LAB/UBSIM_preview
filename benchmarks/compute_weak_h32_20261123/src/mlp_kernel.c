#include "bench_kernel.h"

/* Weak-scaling variant: every host computes one token vector. */
#define TOKENS 1ULL
#define INPUT_DIM 64ULL
#define HIDDEN_DIM 256ULL
#define OUTPUT_DIM 64ULL
#define OUTPUT_SCALE 1000000.0f

static float input[TOKENS * INPUT_DIM];
static float weight1[INPUT_DIM * HIDDEN_DIM];
static float weight2[HIDDEN_DIM * OUTPUT_DIM];
static float hidden[HIDDEN_DIM];

void bench_shard_range(uint64_t shard_id, uint64_t total_shards,
                       uint64_t *begin, uint64_t *end)
{
    (void)total_shards;
    *begin = TOKENS * shard_id;
    *end = TOKENS * (shard_id + 1ULL);
}

static void initialize_tensors(void)
{
    for (uint64_t index = 0; index < TOKENS * INPUT_DIM; ++index)
        input[index] = (float)((index % 17ULL) + 1ULL) / 256.0f;
    for (uint64_t index = 0; index < INPUT_DIM * HIDDEN_DIM; ++index)
        weight1[index] = (float)(((index * 7ULL) % 13ULL) + 1ULL) / 512.0f;
    for (uint64_t index = 0; index < HIDDEN_DIM * OUTPUT_DIM; ++index)
        weight2[index] = (float)(((index * 11ULL) % 13ULL) + 1ULL) / 512.0f;
}

__attribute__((noinline))
uint64_t bench_compute_shard(uint64_t shard_id, uint64_t total_shards)
{
    (void)shard_id;
    (void)total_shards;
    initialize_tensors();
    uint64_t partial = 0;
    for (uint64_t token = 0; token < TOKENS; ++token) {
        for (uint64_t h = 0; h < HIDDEN_DIM; ++h) {
            float sum = 0.0f;
            for (uint64_t d = 0; d < INPUT_DIM; ++d)
                sum += input[token * INPUT_DIM + d] * weight1[d * HIDDEN_DIM + h];
            hidden[h] = sum > 0.0f ? sum : 0.0f;
        }
        for (uint64_t output = 0; output < OUTPUT_DIM; ++output) {
            float sum = 0.0f;
            for (uint64_t h = 0; h < HIDDEN_DIM; ++h)
                sum += hidden[h] * weight2[h * OUTPUT_DIM + output];
            partial += (uint64_t)(sum * OUTPUT_SCALE + 0.5f);
        }
    }
    return partial;
}
