#include <stddef.h>
#include <stdint.h>

#include "bench_kernel.h"
#include "mailbox_protocol.h"

#ifndef TOTAL_SHARDS
#define TOTAL_SHARDS 2
#endif
#ifndef DEFAULT_SHARD_ID
#define DEFAULT_SHARD_ID 0
#endif
#ifndef MAX_POLLS
#define MAX_POLLS 20000000ULL
#endif

#ifdef BENCH_GEMM
#define BENCH_NAME "GEMMWeak32x64x64"
#define TOTAL_LABEL "ALIGNED_GEMM_WEAK32x64x64"
#elif defined(BENCH_ATTENTION)
#define BENCH_NAME "Attention64x64"
#define TOTAL_LABEL "ALIGNED_ATTENTION64x64"
#elif defined(BENCH_EMBEDDING)
#define BENCH_NAME "Embedding2048x64L4096"
#define TOTAL_LABEL "ALIGNED_EMBEDDING2048x64L4096"
#elif defined(BENCH_RMSNORM)
#define BENCH_NAME "RMSNorm64x4096"
#define TOTAL_LABEL "ALIGNED_RMSNORM64x4096"
#else
#define BENCH_NAME "MLP64x256x64"
#define TOTAL_LABEL "ALIGNED_MLP64x256x64"
#endif

static long syscall_write(long fd, const void *buf, long count)
{
    long result;
    __asm__ volatile("syscall" : "=a"(result)
                     : "a"(1), "D"(fd), "S"(buf), "d"(count)
                     : "rcx", "r11", "memory");
    return result;
}

static void syscall_exit(long code)
{
    __asm__ volatile("syscall" : : "a"(60), "D"(code)
                     : "rcx", "r11", "memory");
    for (;;) { }
}

static void write_str(const char *text)
{
    long length = 0;
    while (text[length] != '\0') { ++length; }
    syscall_write(1, text, length);
}

static void write_u64(uint64_t value)
{
    char buffer[32];
    int position = 0;
    if (value == 0) {
        buffer[position++] = '0';
    } else {
        char reverse[32];
        int count = 0;
        while (value != 0) {
            reverse[count++] = (char)('0' + value % 10ULL);
            value /= 10ULL;
        }
        while (count != 0) { buffer[position++] = reverse[--count]; }
    }
    syscall_write(1, buffer, position);
}

static void mfence_all(void)
{
    __asm__ volatile("mfence" ::: "memory");
}

static void flush_line(volatile void *address)
{
    __asm__ volatile("clflush (%0)" : : "r"(address) : "memory");
    mfence_all();
}

static volatile struct aligned_slot *mailbox_slot(uint64_t shard_id)
{
    return (volatile struct aligned_slot *)(
        (uintptr_t)MAILBOX_VADDR + shard_id * CACHE_LINE_SIZE);
}

static void publish(uint64_t shard_id, uint64_t begin,
                    uint64_t end, uint64_t partial)
{
    volatile struct aligned_slot *slot = mailbox_slot(shard_id);
    slot->flag = FLAG_EMPTY;
    slot->shard_id = shard_id;
    slot->range_begin = begin;
    slot->range_end = end;
    slot->partial = partial;
    slot->checksum = aligned_slot_checksum(shard_id, begin, end, partial);
    slot->reserved0 = 0;
    slot->reserved1 = 0;
    mfence_all();
    slot->flag = FLAG_READY;
    flush_line(slot);
}

static int observe(uint64_t shard_id, struct aligned_slot *snapshot)
{
    volatile struct aligned_slot *slot = mailbox_slot(shard_id);
    flush_line(slot);
    if (slot->flag != FLAG_READY) { return 0; }
    snapshot->flag = slot->flag;
    snapshot->shard_id = slot->shard_id;
    snapshot->range_begin = slot->range_begin;
    snapshot->range_end = slot->range_end;
    snapshot->partial = slot->partial;
    snapshot->checksum = slot->checksum;
    snapshot->reserved0 = slot->reserved0;
    snapshot->reserved1 = slot->reserved1;
    flush_line(slot);
    return slot->flag == FLAG_READY && aligned_slot_valid(snapshot);
}

static void print_local(uint64_t shard_id, uint64_t begin,
                        uint64_t end, uint64_t partial)
{
    write_str("aligned reducer: local shard="); write_u64(shard_id);
    write_str(" bench=" BENCH_NAME " range="); write_u64(begin);
    write_str("-"); write_u64(end - 1ULL);
    write_str(" partial="); write_u64(partial); write_str("\n");
}

static void print_start(const char *role, uint64_t shard_id,
                        uint64_t begin, uint64_t end)
{
    write_str("aligned "); write_str(role); write_str(": start shard=");
    write_u64(shard_id); write_str(" bench=" BENCH_NAME " range=");
    write_u64(begin); write_str("-"); write_u64(end - 1ULL);
    write_str("\n");
}

static void run_worker(void)
{
    uint64_t begin = 0, end = 0;
    bench_shard_range(DEFAULT_SHARD_ID, TOTAL_SHARDS, &begin, &end);
#ifndef BENCH_GEMM
    print_start("worker", DEFAULT_SHARD_ID, begin, end);
#endif
    uint64_t partial = bench_compute_shard(DEFAULT_SHARD_ID, TOTAL_SHARDS);
    publish(DEFAULT_SHARD_ID, begin, end, partial);
    write_str("aligned worker: published shard=");
    write_u64(DEFAULT_SHARD_ID);
    write_str(" bench=" BENCH_NAME " partial=");
    write_u64(partial); write_str("\n");
}

static void run_reducer(void)
{
    const uint64_t reducer = TOTAL_SHARDS - 1ULL;
    uint64_t begin = 0, end = 0;
    bench_shard_range(reducer, TOTAL_SHARDS, &begin, &end);
#ifndef BENCH_GEMM
    print_start("reducer", reducer, begin, end);
#endif
    uint64_t total = bench_compute_shard(reducer, TOTAL_SHARDS);
    print_local(reducer, begin, end, total);

    for (uint64_t shard = 0; shard < reducer; ++shard) {
        struct aligned_slot snapshot;
        uint64_t poll = 0;
        for (; poll < MAX_POLLS; ++poll) {
            if (observe(shard, &snapshot)) { break; }
        }
        if (poll == MAX_POLLS) {
            write_str("aligned reducer: timeout shard=");
            write_u64(shard); write_str("\n"); syscall_exit(2);
        }
        total += snapshot.partial;
        write_str("aligned reducer: received shard=");
        write_u64(shard); write_str(" bench=" BENCH_NAME " polls=");
        write_u64(poll + 1ULL); write_str("\n");
    }
    write_str(TOTAL_LABEL " total checksum = ");
    write_u64(total); write_str("\n");
}

void _start(void)
{
#ifdef BENCH_SELFTEST
    uint64_t total = 0;
    for (uint64_t shard = 0; shard < TOTAL_SHARDS; ++shard) {
        total += bench_compute_shard(shard, TOTAL_SHARDS);
    }
    write_str(TOTAL_LABEL " selftest checksum = ");
    write_u64(total); write_str("\n");
#elif defined(DEFAULT_ROLE_REDUCER)
    run_reducer();
#else
    run_worker();
#endif
    syscall_exit(0);
}
