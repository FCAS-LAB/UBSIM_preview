#ifndef ALIGNED_BENCH_KERNEL_H
#define ALIGNED_BENCH_KERNEL_H

#include <stdint.h>

uint64_t bench_compute_shard(uint64_t shard_id, uint64_t total_shards);
void bench_shard_range(uint64_t shard_id, uint64_t total_shards,
                       uint64_t *begin, uint64_t *end);

#endif
