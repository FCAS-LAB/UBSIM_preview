#ifndef TOTAL_SHARDS
#define TOTAL_SHARDS 2ULL
#endif
#ifndef DEFAULT_SHARD_ID
#define DEFAULT_SHARD_ID 0ULL
#endif
#include <stdint.h>

#include "moe_combine_protocol.h"

/* GCC may lower large freestanding stack clears to memset at H128. */
void *memset(void *destination, int value, unsigned long count)
{
    volatile unsigned char *bytes = (volatile unsigned char *)destination;
    while (count != 0) {
        *bytes++ = (unsigned char)value;
        --count;
    }
    return destination;
}

#ifndef MAX_POLLS
#define MAX_POLLS 20000000ULL
#endif

#ifdef MOE_PROFILE
static uint64_t profile_wait_wakeups;
static uint64_t profile_doorbell_reads;
static uint64_t profile_record_reads;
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
#ifdef MOE_GEM5_EXIT
    (void)code;
    __asm__ volatile(".byte 0x0f, 0x04; .word 0x21" ::: "memory");
#else
    __asm__ volatile("syscall" : : "a"(60), "D"(code) : "rcx", "r11", "memory");
#endif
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
    char reverse[32];
    int position = 0;
    int count = 0;
    if (value == 0) { buffer[position++] = '0'; }
    while (value != 0) {
        reverse[count++] = (char)('0' + value % 10ULL);
        value /= 10ULL;
    }
    while (count != 0) { buffer[position++] = reverse[--count]; }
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

static volatile struct moe_dispatch_record *record_slot(uint64_t source,
                                                         uint64_t destination,
                                                         uint64_t index)
{
    uint64_t page = moe_channel_page(source, destination, TOTAL_SHARDS);
    return (volatile struct moe_dispatch_record *)(
        (uintptr_t)MOE_MAILBOX_VADDR + page * MOE_MAILBOX_PAGE_SIZE
        + MOE_CACHE_LINE_SIZE + index * MOE_CACHE_LINE_SIZE);
}

static volatile uint64_t *doorbell_slot(uint64_t source, uint64_t destination)
{
    uint64_t page = moe_channel_page(source, destination, TOTAL_SHARDS);
    return (volatile uint64_t *)(uintptr_t)(
        MOE_EVENT_ALIAS_VADDR + page * MOE_MAILBOX_PAGE_SIZE);
}

static void publish_record(uint64_t expert_owner, uint64_t token_owner,
                           uint64_t index, uint64_t token,
                           uint64_t expert, uint64_t route)
{
    volatile struct moe_dispatch_record *record =
        record_slot(expert_owner, token_owner, index);
    uint64_t payload[MOE_PAYLOAD_WORDS];
    record->flag = 0;
    record->source_token = (token_owner << 32) | token;
    record->expert_route = (expert << 32) | route;
    for (uint64_t word = 0; word < MOE_PAYLOAD_WORDS; ++word) {
        payload[word] = moe_combine_payload_word(token, expert, route, word);
        record->payload[word] = payload[word];
    }
    record->checksum = moe_combine_record_checksum(
        token_owner, token, expert, route, payload);
    mfence_all();
    record->flag = MOE_RECORD_READY;
    flush_line(record);
#ifndef MOE_RECORD_READY_SIGNAL
    volatile uint64_t *doorbell = doorbell_slot(expert_owner, token_owner);
    mfence_all();
    *doorbell = moe_doorbell_value(MOE_DOORBELL_EPOCH, index + 1ULL);
    mfence_all();
#endif
}

static void publish_doorbell(uint64_t source, uint64_t destination,
                             uint64_t count)
{
#ifdef MOE_RECORD_READY_SIGNAL
    (void)source;
    (void)destination;
    (void)count;
#else
    volatile uint64_t *doorbell = doorbell_slot(source, destination);
    mfence_all();
    *doorbell = moe_doorbell_value(MOE_DOORBELL_EPOCH, count);
    mfence_all();
#endif
}

static uint64_t read_doorbell(uint64_t source, uint64_t destination)
{
    volatile uint64_t *doorbell = doorbell_slot(source, destination);
#ifndef MOE_RECORD_READY_SIGNAL
    flush_line(doorbell);
#endif
    mfence_all();
    uint64_t value = *doorbell;
    mfence_all();
#ifdef MOE_PROFILE
    ++profile_doorbell_reads;
#endif
    return value;
}

static int read_record(uint64_t expert_owner, uint64_t token_owner,
                       uint64_t index, struct moe_dispatch_record *snapshot)
{
    volatile struct moe_dispatch_record *record =
        record_slot(expert_owner, token_owner, index);
    flush_line(record);
    snapshot->flag = record->flag;
    snapshot->source_token = record->source_token;
    snapshot->expert_route = record->expert_route;
    for (uint64_t word = 0; word < MOE_PAYLOAD_WORDS; ++word) {
        snapshot->payload[word] = record->payload[word];
    }
    snapshot->checksum = record->checksum;

#ifdef MOE_PROFILE
    ++profile_record_reads;
#endif

    uint64_t stored_owner = snapshot->source_token >> 32;
    uint64_t token = snapshot->source_token & 0xffffffffULL;
    uint64_t expert = snapshot->expert_route >> 32;
    uint64_t route = snapshot->expert_route & 0xffffffffULL;
    return snapshot->flag == MOE_RECORD_READY
           && stored_owner == token_owner
           && moe_owner_for(expert, TOTAL_SHARDS) == expert_owner
           && snapshot->checksum == moe_combine_record_checksum(
               token_owner, token, expert, route, snapshot->payload);
}

static void wait_for_remote_arrival(void)
{
    volatile uint64_t *wait_word =
        (volatile uint64_t *)(uintptr_t)MOE_RECV_WAIT_VADDR;
    (void)*wait_word;
#ifdef MOE_PROFILE
    ++profile_wait_wakeups;
#endif
}

static void add_route(uint64_t reduced[MOE_GLOBAL_TOKENS][MOE_PAYLOAD_WORDS],
                      uint64_t token, uint64_t expert, uint64_t route)
{
    for (uint64_t word = 0; word < MOE_PAYLOAD_WORDS; ++word) {
        reduced[token][word] +=
            moe_combine_payload_word(token, expert, route, word);
    }
}

static void add_snapshot(
    uint64_t reduced[MOE_GLOBAL_TOKENS][MOE_PAYLOAD_WORDS],
    const struct moe_dispatch_record *snapshot)
{
    uint64_t token = snapshot->source_token & 0xffffffffULL;
    for (uint64_t word = 0; word < MOE_PAYLOAD_WORDS; ++word) {
        reduced[token][word] += snapshot->payload[word];
    }
}

static void run_combine(void)
{
    const uint64_t rank = DEFAULT_SHARD_ID;
    uint64_t reduced[MOE_GLOBAL_TOKENS][MOE_PAYLOAD_WORDS];
    for (uint64_t token = 0; token < MOE_GLOBAL_TOKENS; ++token) {
        for (uint64_t word = 0; word < MOE_PAYLOAD_WORDS; ++word) {
            reduced[token][word] = 0;
        }
    }
    uint64_t sent = 0;
    uint64_t sent_per_destination[TOTAL_SHARDS];
    for (uint64_t destination = 0; destination < TOTAL_SHARDS; ++destination) {
        sent_per_destination[destination] = 0;
    }

    /* Reuse the deterministic dispatch route handle in reverse. */
    for (uint64_t token_owner = 0; token_owner < TOTAL_SHARDS; ++token_owner) {
        for (uint64_t token = moe_token_begin(token_owner, TOTAL_SHARDS);
             token < moe_token_end(token_owner, TOTAL_SHARDS); ++token) {
            for (uint64_t route = 0; route < MOE_TOPK; ++route) {
                uint64_t expert = moe_expert_for(token, route);
                if (moe_owner_for(expert, TOTAL_SHARDS) != rank) { continue; }
                if (token_owner == rank) {
                    add_route(reduced, token, expert, route);
                } else {
                    publish_record(rank, token_owner,
                                   sent_per_destination[token_owner]++,
                                   token, expert, route);
                    ++sent;
#ifdef MOE_PUBLISH_DELAY_CYCLES
                    volatile uint64_t delay_sink = 0;
                    for (uint64_t cycle = 0; cycle < MOE_PUBLISH_DELAY_CYCLES; ++cycle) {
                        delay_sink ^= cycle + sent;
                    }
                    if (delay_sink == UINT64_MAX) { syscall_exit(9); }
#endif
                }
            }
        }
    }

    uint64_t doorbells_sent = 0;
    for (uint64_t destination = 0; destination < TOTAL_SHARDS; ++destination) {
        if (destination != rank && sent_per_destination[destination] != 0) {
            publish_doorbell(rank, destination,
                             sent_per_destination[destination]);
            ++doorbells_sent;
        }
    }

    uint64_t received = 0;
    uint64_t doorbells_received = 0;
    uint64_t source_consumed[TOTAL_SHARDS];
#ifdef MOE_RECORD_READY_SIGNAL
    uint64_t source_progress[TOTAL_SHARDS];
#endif
    uint64_t pending_sources = 0;
    for (uint64_t source = 0; source < TOTAL_SHARDS; ++source) {
        source_consumed[source] = 0;
#ifdef MOE_RECORD_READY_SIGNAL
        source_progress[source] = 0;
#endif
        if (source == rank) { continue; }
        if (moe_combine_transfer_count(source, rank, TOTAL_SHARDS) != 0) {
            ++pending_sources;
        }
    }

    uint64_t wakeups = 0;
    while (pending_sources != 0) {
        wait_for_remote_arrival();
        if (++wakeups > MAX_POLLS) {
            write_str("MOE_COMBINE error: receive wait exhausted\n"); syscall_exit(4);
        }
        for (uint64_t source = 0; source < TOTAL_SHARDS; ++source) {
            if (source == rank || source_consumed[source]) { continue; }
            uint64_t expected =
                moe_combine_transfer_count(source, rank, TOTAL_SHARDS);
            if (expected == 0) { continue; }
#ifdef MOE_RECORD_READY_SIGNAL
            while (source_progress[source] < expected) {
                struct moe_dispatch_record snapshot;
                if (!read_record(source, rank, source_progress[source], &snapshot)) {
                    break;
                }
                add_snapshot(reduced, &snapshot);
                ++received;
                ++source_progress[source];
#ifdef MOE_PROFILE
                write_str("MOE_PROGRESS rank="); write_u64(rank);
                write_str(" source="); write_u64(source);
                write_str(" index="); write_u64(source_progress[source] - 1ULL);
                write_str(" received="); write_u64(received);
                write_str("\n");
#endif
            }
            if (source_progress[source] != expected) { continue; }
            source_consumed[source] = 1;
            --pending_sources;
#else
            uint64_t doorbell = read_doorbell(source, rank);
            if (doorbell == 0) { continue; }
            if (moe_doorbell_epoch(doorbell) != MOE_DOORBELL_EPOCH ||
                moe_doorbell_count(doorbell) != expected) {
                write_str("MOE_COMBINE error: invalid doorbell\n"); syscall_exit(4);
            }
            source_consumed[source] = 1;
            --pending_sources;
            ++doorbells_received;
            for (uint64_t index = 0; index < expected; ++index) {
                struct moe_dispatch_record snapshot;
                if (!read_record(source, rank, index, &snapshot)) {
                    write_str("MOE_COMBINE error: invalid payload\n"); syscall_exit(4);
                }
                add_snapshot(reduced, &snapshot);
                ++received;
            }
#endif
        }
    }

#ifdef MOE_RECORD_READY_SIGNAL
    doorbells_sent = 0;
    doorbells_received = 0;
#endif

    uint64_t checksum = moe_combine_reduced_checksum(rank, reduced, TOTAL_SHARDS);
    uint64_t expected = moe_combine_expected_rank_checksum(rank, TOTAL_SHARDS);
    write_str("MOE_COMBINE rank="); write_u64(rank);
    write_str(" sent="); write_u64(sent);
    write_str(" received="); write_u64(received);
    write_str(" doorbells_sent="); write_u64(doorbells_sent);
    write_str(" doorbells_received="); write_u64(doorbells_received);
    write_str(" checksum="); write_u64(checksum);
    write_str(" expected="); write_u64(expected);
#ifdef MOE_PROFILE
    write_str(" profile_waits="); write_u64(profile_wait_wakeups);
    write_str(" profile_doorbell_reads="); write_u64(profile_doorbell_reads);
    write_str(" profile_record_reads="); write_u64(profile_record_reads);
#endif
    write_str("\n");
    if (checksum != expected
        || sent != moe_combine_expected_sent_count(rank, TOTAL_SHARDS)
        || received != moe_combine_expected_received_count(rank, TOTAL_SHARDS)) {
        syscall_exit(5);
    }
}

void _start(void)
{
#ifdef BENCH_SELFTEST
    for (uint64_t rank = 0; rank < TOTAL_SHARDS; ++rank) {
        write_str("MOE_COMBINE selftest rank="); write_u64(rank);
        write_str(" checksum=");
        write_u64(moe_combine_expected_rank_checksum(rank, TOTAL_SHARDS));
        write_str(" received=");
        write_u64(moe_combine_expected_received_count(rank, TOTAL_SHARDS));
        write_str("\n");
    }
#else
    run_combine();
#endif
    syscall_exit(0);
}
