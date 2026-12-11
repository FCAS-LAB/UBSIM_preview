#include "bench_kernel.h"

/* Distributed row tiles: global M=32*H; N=K=64.  Each process stores only
 * its own A/C tile, so compute, initialization and storage stay constant.
 * The existing mailbox frontend reports global row ranges and partial sums. */
#define ROWS_PER_HOST 32ULL
#define N 64ULL
#define K 64ULL

static float matrix_a[ROWS_PER_HOST * K];
static float matrix_b[K * N];
static float matrix_c[ROWS_PER_HOST * N];

void bench_shard_range(uint64_t shard_id, uint64_t total_shards,
                       uint64_t *begin, uint64_t *end)
{
    (void)total_shards;
    *begin = ROWS_PER_HOST * shard_id;
    *end = ROWS_PER_HOST * (shard_id + 1ULL);
}

__attribute__((noinline))
uint64_t bench_compute_shard(uint64_t shard_id, uint64_t total_shards)
{
    /* Constant inputs make every shard mathematically equivalent, while
     * execution still performs all scalar float multiply/add operations. */
    (void)shard_id;
    (void)total_shards;
    for (uint64_t index = 0; index < ROWS_PER_HOST * K; ++index) {
        matrix_a[index] = 0.01f;
    }
    for (uint64_t index = 0; index < K * N; ++index) {
        matrix_b[index] = 0.02f;
    }
    for (uint64_t row = 0; row < ROWS_PER_HOST; ++row) {
        for (uint64_t column = 0; column < N; ++column) {
            float sum = 0.0f;
            for (uint64_t inner = 0; inner < K; ++inner) {
                sum += matrix_a[row * K + inner]
                     * matrix_b[inner * N + column];
            }
            matrix_c[row * N + column] = sum;
        }
    }
    float partial = 0.0f;
    for (uint64_t row = 0; row < ROWS_PER_HOST; ++row) {
        for (uint64_t column = 0; column < N; ++column) {
            partial += matrix_c[row * N + column];
        }
    }
    return (uint64_t)(partial * 1000000.0f);
}
