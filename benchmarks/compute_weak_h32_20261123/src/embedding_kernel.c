#include "bench_kernel.h"

/* Weak-scaling variant: every host performs 4096 table lookups. */
#define TABLE_ROWS 2048ULL
#define EMBEDDING_DIMENSION 64ULL
#define TOTAL_LOOKUPS 4096ULL
#define HOT_ROWS 256ULL
#define OUTPUT_SCALE 1000000.0f

static float embedding_table[TABLE_ROWS * EMBEDDING_DIMENSION];

void bench_shard_range(uint64_t shard_id, uint64_t total_shards,
                       uint64_t *begin, uint64_t *end)
{
    (void)total_shards;
    *begin = TOTAL_LOOKUPS * shard_id;
    *end = TOTAL_LOOKUPS * (shard_id + 1ULL);
}

static uint64_t mix64(uint64_t value)
{
    value ^= value >> 33;
    value *= 0xff51afd7ed558ccdULL;
    value ^= value >> 33;
    value *= 0xc4ceb9fe1a85ec53ULL;
    value ^= value >> 33;
    return value;
}

static void initialize_table(void)
{
    for (uint64_t index = 0; index < TABLE_ROWS * EMBEDDING_DIMENSION; ++index)
        embedding_table[index] =
            (float)(((index * 17ULL + 3ULL) % 251ULL) + 1ULL) / 256.0f;
}

static uint64_t lookup_row(uint64_t lookup)
{
    const uint64_t mixed = mix64((lookup + 1ULL) * 0x9E3779B97F4A7C15ULL
        + 0xD1B54A32D192ED03ULL);
    if ((lookup & 7ULL) != 0ULL) return mixed % HOT_ROWS;
    return mixed % TABLE_ROWS;
}

__attribute__((noinline))
uint64_t bench_compute_shard(uint64_t shard_id, uint64_t total_shards)
{
    (void)total_shards;
    initialize_table();
    uint64_t partial = 0;
    for (uint64_t lookup = 0; lookup < TOTAL_LOOKUPS; ++lookup) {
        const uint64_t global_lookup = TOTAL_LOOKUPS * shard_id + lookup;
        const uint64_t row = lookup_row(global_lookup);
        const uint64_t row_base = row * EMBEDDING_DIMENSION;
        for (uint64_t dimension = 0; dimension < EMBEDDING_DIMENSION; ++dimension)
            partial += (uint64_t)(embedding_table[row_base + dimension]
                                  * OUTPUT_SCALE + 0.5f);
    }
    return partial;
}
