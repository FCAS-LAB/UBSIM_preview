#ifndef TOTAL_SHARDS
#define TOTAL_SHARDS 2ULL
#endif
#ifndef DEFAULT_SHARD_ID
#define DEFAULT_SHARD_ID 0ULL
#endif
#include <stdint.h>

#include "moe_dispatch_protocol.h"

#ifndef MAX_POLLS
#define MAX_POLLS 20000000ULL
#endif
#ifndef MOE_ROUNDS
#define MOE_ROUNDS 1ULL
#endif
static uint64_t current_round;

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
    __asm__ volatile("syscall" : : "a"(60), "D"(code) : "rcx", "r11", "memory");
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
#ifdef MOE_PAIR_LAYOUT
    uint64_t page = moe_channel_page(source, destination, TOTAL_SHARDS) + current_round * TOTAL_SHARDS * TOTAL_SHARDS;
#else
    uint64_t page = source;
    (void)destination;
#endif
    return (volatile struct moe_dispatch_record *)(
        (uintptr_t)MOE_MAILBOX_VADDR + page * MOE_MAILBOX_PAGE_SIZE
        + MOE_CACHE_LINE_SIZE + index * MOE_CACHE_LINE_SIZE);
}

static volatile uint64_t *doorbell_slot(uint64_t source, uint64_t destination)
{
#ifdef MOE_PAIR_LAYOUT
    uint64_t page = moe_channel_page(source, destination, TOTAL_SHARDS) + current_round * TOTAL_SHARDS * TOTAL_SHARDS;
#else
    uint64_t page = source;
    (void)destination;
#endif
    return (volatile uint64_t *)(uintptr_t)(
        MOE_EVENT_ALIAS_VADDR + page * MOE_MAILBOX_PAGE_SIZE);
}

static void publish_record(uint64_t source, uint64_t destination,
                           uint64_t index, uint64_t token,
                           uint64_t expert, uint64_t route)
{
    volatile struct moe_dispatch_record *record = record_slot(source, destination, index);
    uint64_t payload[MOE_PAYLOAD_WORDS];
    record->flag = 0;
    record->source_token = (source << 32) | token;
    record->expert_route = (expert << 32) | route;
    for (uint64_t word = 0; word < MOE_PAYLOAD_WORDS; ++word) {
        payload[word] = moe_payload_word(token, route, word);
        record->payload[word] = payload[word];
    }
    record->checksum = moe_record_checksum(source, token, expert, route, payload);
    mfence_all();
    record->flag = MOE_RECORD_READY;
    flush_line(record);
}

static void publish_doorbell(uint64_t source, uint64_t destination,
                             uint64_t count)
{
    volatile uint64_t *doorbell = doorbell_slot(source, destination);
    mfence_all();
    *doorbell = moe_doorbell_value(MOE_DOORBELL_EPOCH, count);
    mfence_all();
}

static uint64_t read_doorbell(uint64_t source, uint64_t destination)
{
    volatile uint64_t *doorbell = doorbell_slot(source, destination);
    mfence_all();
    uint64_t value = *doorbell;
    mfence_all();
    return value;
}

static int read_record(uint64_t source, uint64_t destination, uint64_t index,
                       struct moe_dispatch_record *snapshot)
{
    volatile struct moe_dispatch_record *record = record_slot(source, destination, index);
    flush_line(record);
    snapshot->flag = record->flag;
    snapshot->source_token = record->source_token;
    snapshot->expert_route = record->expert_route;
    for (uint64_t word = 0; word < MOE_PAYLOAD_WORDS; ++word) {
        snapshot->payload[word] = record->payload[word];
    }
    snapshot->checksum = record->checksum;
    return moe_record_valid(snapshot, source);
}

static void wait_for_remote_arrival(void)
{
    volatile uint64_t *wait_word = (volatile uint64_t *)(uintptr_t)MOE_RECV_WAIT_VADDR;
    (void)*wait_word;
}

static void run_dispatch_once(void)
{
    const uint64_t rank = DEFAULT_SHARD_ID;
    uint64_t local_checksum = 0;
    uint64_t sent = 0;
    uint64_t sent_per_destination[TOTAL_SHARDS];
    for (uint64_t destination = 0; destination < TOTAL_SHARDS; ++destination) {
        sent_per_destination[destination] = 0;
    }
    for (uint64_t token = moe_token_begin(rank, TOTAL_SHARDS);
         token < moe_token_end(rank, TOTAL_SHARDS); ++token) {
        for (uint64_t route = 0; route < MOE_TOPK; ++route) {
            uint64_t expert = moe_expert_for(token, route);
            uint64_t destination = moe_owner_for(expert, TOTAL_SHARDS);
            uint64_t checksum = moe_route_checksum(rank, token, expert, route);
            if (destination == rank) {
                local_checksum += checksum;
            } else {
                if (sent_per_destination[destination] * MOE_CACHE_LINE_SIZE
                    >= MOE_RECORDS_PER_CHANNEL * MOE_CACHE_LINE_SIZE) {
                    write_str("MOE_DISPATCH error: send ring exhausted\n"); syscall_exit(3);
                }
                publish_record(rank, destination,
                               sent_per_destination[destination]++,
                               token, expert, route);
                ++sent;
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

    uint64_t remote_checksum = 0;
    uint64_t received = 0;
    uint64_t doorbells_received = 0;
    uint64_t source_consumed[TOTAL_SHARDS];
    uint64_t pending_sources = 0;
    for (uint64_t source = 0; source < TOTAL_SHARDS; ++source) {
        source_consumed[source] = 0;
        if (source == rank) { continue; }
        uint64_t expected = moe_expected_transfer_count(source, rank, TOTAL_SHARDS);
        if (expected != 0) { ++pending_sources; }
    }

    uint64_t wakeups = 0;
    while (pending_sources != 0) {
        wait_for_remote_arrival();
        if (++wakeups > MAX_POLLS) {
            write_str("MOE_DISPATCH error: receive wait exhausted\n"); syscall_exit(4);
        }

        /* recv-wait is destination-granular: any source may have supplied
         * the delivery that woke this rank.  Scan every unfinished source
         * instead of assuming doorbells arrive in source-number order. */
        for (uint64_t source = 0; source < TOTAL_SHARDS; ++source) {
            if (source == rank || source_consumed[source]) { continue; }
            uint64_t expected = moe_expected_transfer_count(source, rank, TOTAL_SHARDS);
            if (expected == 0) { continue; }
            uint64_t doorbell = read_doorbell(source, rank);
            if (doorbell == 0) { continue; }
            if (moe_doorbell_epoch(doorbell) != MOE_DOORBELL_EPOCH ||
                moe_doorbell_count(doorbell) != expected) {
                write_str("MOE_DISPATCH error: invalid doorbell\n"); syscall_exit(4);
            }
            source_consumed[source] = 1;
            --pending_sources;
            ++doorbells_received;
            for (uint64_t index = 0; index < expected; ++index) {
                struct moe_dispatch_record snapshot;
                if (!read_record(source, rank, index, &snapshot)) {
                    write_str("MOE_DISPATCH error: invalid payload\n"); syscall_exit(4);
                }
                remote_checksum += snapshot.checksum;
                ++received;
            }
        }
    }

    uint64_t checksum = local_checksum + remote_checksum;
    uint64_t expected = moe_expected_rank_checksum(rank, TOTAL_SHARDS);
    write_str("MOE_DISPATCH rank="); write_u64(rank);
    write_str(" sent="); write_u64(sent);
    write_str(" received="); write_u64(received);
    write_str(" doorbells_sent="); write_u64(doorbells_sent);
    write_str(" doorbells_received="); write_u64(doorbells_received);
    write_str(" checksum="); write_u64(checksum);
    write_str(" expected="); write_u64(expected);
    write_str("\n");
    if (checksum != expected
        || sent != moe_expected_sent_count(rank, TOTAL_SHARDS)
        || received != moe_expected_received_count(rank, TOTAL_SHARDS)) {
        syscall_exit(5);
    }
}

/* Diagnostic only: preserves the same records and receiver polling while
 * removing the simultaneous opposite-direction producer. */
static void run_one_way_probe(void)
{
    const uint64_t rank = DEFAULT_SHARD_ID;
    const uint64_t sender = 0;
    const uint64_t receiver = 1;
    const uint64_t expected = moe_expected_transfer_checksum(
        sender, receiver, TOTAL_SHARDS);
    uint64_t sent = 0;
    uint64_t received = 0;
    uint64_t checksum = 0;

    if (rank == receiver) {
#ifdef MOE_ONE_WAY_PROBE_DELAY
        volatile uint64_t delay_sink = 0;
        for (uint64_t cycle = 0; cycle < 1000000ULL; ++cycle) {
            delay_sink += cycle;
        }
        if (delay_sink == 0) { syscall_exit(8); }
#endif
        wait_for_remote_arrival();
    }

    if (rank == sender) {
        for (uint64_t token = moe_token_begin(rank, TOTAL_SHARDS);
             token < moe_token_end(rank, TOTAL_SHARDS); ++token) {
            for (uint64_t route = 0; route < MOE_TOPK; ++route) {
                uint64_t expert = moe_expert_for(token, route);
                if (moe_owner_for(expert, TOTAL_SHARDS) == receiver) {
                    publish_record(rank, receiver, sent++, token, expert, route);
                    checksum += moe_route_checksum(rank, token, expert, route);
#ifdef MOE_ONE_WAY_PROBE_DELAY
                    for (uint64_t cycle = 0; cycle < 10000ULL; ++cycle) {
                        checksum ^= moe_mix64(cycle + sent);
                        checksum ^= moe_mix64(cycle + sent);
                    }
#endif
                }
            }
        }
        publish_doorbell(sender, receiver, sent);
    } else {
        uint64_t doorbell = read_doorbell(sender, receiver);
        if (moe_doorbell_epoch(doorbell) != MOE_DOORBELL_EPOCH ||
            moe_doorbell_count(doorbell) != MOE_REMOTE_RECORDS_PER_SOURCE) {
            write_str("MOE_DISPATCH probe error: invalid doorbell\n"); syscall_exit(6);
        }
        for (uint64_t index = 0; index < MOE_REMOTE_RECORDS_PER_SOURCE; ++index) {
            struct moe_dispatch_record snapshot;
            if (!read_record(sender, receiver, index, &snapshot)) {
                write_str("MOE_DISPATCH probe error: invalid payload\n"); syscall_exit(6);
            }
            checksum += snapshot.checksum;
            ++received;
        }
    }

    write_str("MOE_DISPATCH_PROBE rank="); write_u64(rank);
    write_str(" sent="); write_u64(sent);
    write_str(" received="); write_u64(received);
    write_str(" checksum="); write_u64(checksum);
    write_str(" expected="); write_u64(expected);
    write_str("\n");
    if (checksum != expected || sent + received != MOE_REMOTE_RECORDS_PER_SOURCE) {
        syscall_exit(7);
    }
}

static void run_dispatch(void)
{
    for (current_round = 0; current_round < MOE_ROUNDS; ++current_round) { run_dispatch_once(); }
}

void _start(void)
{
#ifdef BENCH_SELFTEST
    for (uint64_t rank = 0; rank < TOTAL_SHARDS; ++rank) {
        write_str("MOE_DISPATCH selftest rank="); write_u64(rank);
        write_str(" checksum="); write_u64(moe_expected_rank_checksum(rank, TOTAL_SHARDS));
        write_str(" received="); write_u64(moe_expected_received_count(rank, TOTAL_SHARDS));
        write_str("\n");
    }
#else
#ifdef MOE_ONE_WAY_PROBE
    run_one_way_probe();
#else
    run_dispatch();
#endif
#endif
    syscall_exit(0);
}
