#ifndef DEFAULT_SHARD_ID
#define DEFAULT_SHARD_ID 0ULL
#endif
#ifndef MAX_POLLS
#define MAX_POLLS 20000000ULL
#endif

#include <stdint.h>

#include "collective_kernel.h"

#ifndef COLLECTIVE_ROUNDS
#define COLLECTIVE_ROUNDS 1ULL
#endif

static uint64_t current_round;

static long syscall_write(long fd, const void *buffer, long count)
{
    long result;
    __asm__ volatile("syscall" : "=a"(result)
                     : "a"(1), "D"(fd), "S"(buffer), "d"(count)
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
    while (text[length] != '\0') {
        ++length;
    }
    syscall_write(1, text, length);
}

static void write_u64(uint64_t value)
{
    char buffer[32];
    char reverse[32];
    int position = 0;
    int count = 0;
    if (value == 0) {
        buffer[position++] = '0';
    }
    while (value != 0) {
        reverse[count++] = (char)('0' + value % 10ULL);
        value /= 10ULL;
    }
    while (count != 0) {
        buffer[position++] = reverse[--count];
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

static volatile struct collective_record *record_slot(
    uint64_t source, uint64_t destination, uint64_t phase)
{
    uint64_t page = collective_channel_page(source, destination) +
                   current_round * TOTAL_SHARDS * TOTAL_SHARDS;
    return (volatile struct collective_record *)(
        (uintptr_t)COLLECTIVE_MAILBOX_VADDR
        + page * COLLECTIVE_MAILBOX_PAGE_SIZE
        + phase * COLLECTIVE_CACHE_LINE_SIZE);
}

static volatile uint64_t *doorbell_slot(uint64_t source,
                                        uint64_t destination,
                                        uint64_t phase)
{
    uint64_t page = collective_channel_page(source, destination) +
                   current_round * TOTAL_SHARDS * TOTAL_SHARDS;
    /*
     * AllGather reuses one source/destination page for all ring phases.
     * Keep each phase on its own cache line and place the doorbell area in
     * the upper half of the page, away from the record area (which starts at
     * offset 64).  The old 8-byte stride put all H16/H32 doorbells in one
     * cache line; the page-route/cache path could then expose a stale or
     * partially updated phase value.  The 0x800 base leaves room for the
     * largest record table and supports up to 32 phases in a 4 KiB page.
     */
    const uint64_t doorbell_base = 0x800ULL;
    return (volatile uint64_t *)(
        (uintptr_t)COLLECTIVE_EVENT_ALIAS_VADDR
        + page * COLLECTIVE_MAILBOX_PAGE_SIZE
        + doorbell_base
        + (phase - 1ULL) * COLLECTIVE_CACHE_LINE_SIZE);
}

static int transport_send(
    void *context, uint64_t source, uint64_t destination, uint64_t phase,
    uint64_t item, const uint64_t payload[COLLECTIVE_PAYLOAD_WORDS])
{
    (void)context;
    if (phase == 0 || phase > COLLECTIVE_MAX_PHASES) {
        return 1;
    }
    volatile struct collective_record *record =
        record_slot(source, destination, phase);
    record->flag = 0;
    record->source_phase = (source << 32) | phase;
    record->item = item;
    for (uint64_t word = 0; word < COLLECTIVE_PAYLOAD_WORDS; ++word) {
        record->payload[word] = payload[word];
    }
    record->checksum =
        collective_record_checksum(source, phase, item, payload);
    mfence_all();
    record->flag = COLLECTIVE_RECORD_READY;
    flush_line(record);

#ifndef COLLECTIVE_RECORD_READY_SIGNAL
    volatile uint64_t *doorbell =
        doorbell_slot(source, destination, phase);
    mfence_all();
    *doorbell = collective_doorbell_value(phase);
    mfence_all();
#endif
    return 0;
}

static uint64_t read_doorbell(uint64_t source, uint64_t destination,
                              uint64_t phase)
{
    volatile uint64_t *doorbell =
        doorbell_slot(source, destination, phase);
    // TQ mode still uses a cacheable event alias.  Invalidate the line before
    // every poll so a doorbell written by ns-3 cannot remain hidden behind
    // the first cached zero value at H16/H32.
    flush_line(doorbell);
    mfence_all();
    uint64_t value = *doorbell;
    mfence_all();
    return value;
}

static void wait_for_remote_arrival(void)
{
    volatile uint64_t *wait_word =
        (volatile uint64_t *)(uintptr_t)COLLECTIVE_RECV_WAIT_VADDR;

    (void)*wait_word;
}

static int transport_receive(void *context, uint64_t source,
                             uint64_t destination, uint64_t phase,
                             uint64_t expected_item,
                             struct collective_record *snapshot)
{
    (void)context;
#ifdef COLLECTIVE_RECORD_READY_SIGNAL
    volatile struct collective_record *record =
        record_slot(source, destination, phase);
    for (uint64_t wakeup = 0; wakeup < MAX_POLLS; ++wakeup) {
        wait_for_remote_arrival();
        flush_line(record);
        snapshot->flag = record->flag;
        snapshot->source_phase = record->source_phase;
        snapshot->item = record->item;
        for (uint64_t word = 0; word < COLLECTIVE_PAYLOAD_WORDS; ++word) {
            snapshot->payload[word] = record->payload[word];
        }
        snapshot->checksum = record->checksum;
        if (snapshot->flag == 0) {
            continue;
        }
        return snapshot->flag == COLLECTIVE_RECORD_READY
                   && (snapshot->source_phase >> 32) == source
                   && (snapshot->source_phase & 0xffffffffULL) == phase
                   && snapshot->item == expected_item
                   && snapshot->checksum == collective_record_checksum(
                          source, phase, expected_item, snapshot->payload)
               ? 0
               : 4;
    }
    return 3;
#else
    uint64_t doorbell = 0;
    for (uint64_t wakeup = 0; wakeup < MAX_POLLS; ++wakeup) {
        wait_for_remote_arrival();
        doorbell = read_doorbell(source, destination, phase);
        if (collective_doorbell_phase(doorbell) == phase
            && collective_doorbell_count(doorbell) == 1ULL) {
            break;
        }
        if (doorbell != 0) {
            return 2;
        }
    }
    if (collective_doorbell_phase(doorbell) != phase
        || collective_doorbell_count(doorbell) != 1ULL) {
        return 3;
    }

    volatile struct collective_record *record =
        record_slot(source, destination, phase);
    flush_line(record);
    snapshot->flag = record->flag;
    snapshot->source_phase = record->source_phase;
    snapshot->item = record->item;
    for (uint64_t word = 0; word < COLLECTIVE_PAYLOAD_WORDS; ++word) {
        snapshot->payload[word] = record->payload[word];
    }
    snapshot->checksum = record->checksum;
    return snapshot->flag == COLLECTIVE_RECORD_READY
               && (snapshot->source_phase >> 32) == source
               && (snapshot->source_phase & 0xffffffffULL) == phase
               && snapshot->item == expected_item
               && snapshot->checksum == collective_record_checksum(
                      source, phase, expected_item, snapshot->payload)
           ? 0
           : 4;
#endif
}

static void print_result(uint64_t rank, const struct collective_result *result,
                         uint64_t expected)
{
    write_str("COLLECTIVE_" COLLECTIVE_LABEL " rank=");
    write_u64(rank);
    write_str(" sent=");
    write_u64(result->sent);
    write_str(" received=");
    write_u64(result->received);
    write_str(" doorbells_sent=");
#ifdef COLLECTIVE_RECORD_READY_SIGNAL
    write_u64(0);
#else
    write_u64(result->sent);
#endif
    write_str(" doorbells_received=");
#ifdef COLLECTIVE_RECORD_READY_SIGNAL
    write_u64(0);
#else
    write_u64(result->received);
#endif
    write_str(" checksum=");
    write_u64(result->checksum);
    write_str(" expected=");
    write_u64(expected);
    write_str("\n");
}

__attribute__((noreturn)) void collective_entry(void)
{
#ifdef BENCH_SELFTEST
    for (uint64_t rank = 0; rank < TOTAL_SHARDS; ++rank) {
        write_str("COLLECTIVE_" COLLECTIVE_LABEL " selftest rank=");
        write_u64(rank);
        write_str(" phases=");
        write_u64(collective_phase_count());
        write_str(" expected=");
        write_u64(collective_expected_checksum(rank));
        write_str("\n");
    }
    syscall_exit(0);
#else
    const uint64_t rank = DEFAULT_SHARD_ID;
    const struct collective_transport transport = {
        .context = (void *)0,
        .send = transport_send,
        .receive = transport_receive,
    };
    struct collective_result result = {0, 0, 0};
    uint64_t expected = collective_expected_checksum(rank);
    uint64_t phases = collective_phase_count();
    for (uint64_t round = 0; round < COLLECTIVE_ROUNDS; ++round) {
        current_round = round;
        int rc = collective_run(rank, &transport, &result);
        if (rc != 0 || result.checksum != expected ||
            result.sent != phases || result.received != phases) {
            write_str("COLLECTIVE_" COLLECTIVE_LABEL " error=");
            write_u64((uint64_t)(rc != 0 ? rc : 5));
            write_str(" rank=");
            write_u64(rank);
            write_str(" round=");
            write_u64(round);
            write_str("\n");
            syscall_exit(4);
        }
    }
    print_result(rank, &result, expected);
    syscall_exit(0);
#endif
}

/* The freestanding guest is entered directly by gem5.  GCC 13 may emit
 * aligned SSE stack stores for the checksum helper, while the Linux process
 * entry stack is only ABI-aligned for a call boundary.  Align it explicitly
 * before entering the C body. */
__asm__(
    ".global _start\n"
    "_start:\n"
    "andq $-16, %rsp\n"
    "call collective_entry\n"
    "ud2\n");
