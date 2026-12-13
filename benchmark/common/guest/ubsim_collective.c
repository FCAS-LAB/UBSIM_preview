#ifndef DEFAULT_SHARD_ID
#define DEFAULT_SHARD_ID 0ULL
#endif
#ifndef MAX_POLLS
#define MAX_POLLS 20000000ULL
#endif

#include <stdint.h>

#include "collective_kernel.h"

static long syscall_write(long fd, const void *buffer, long count)
{
    long result;
    __asm__ volatile("syscall" : "=a"(result)
                     : "a"(1), "D"(fd), "S"(buffer), "d"(count)
                     : "rcx", "r11", "memory");
    return result;
}

static __attribute__((noreturn)) void syscall_exit(long code)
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

static const uint64_t decimal_powers[] = {
    1ULL,
    10ULL,
    100ULL,
    1000ULL,
    10000ULL,
    100000ULL,
    1000000ULL,
    10000000ULL,
    100000000ULL,
    1000000000ULL,
    10000000000ULL,
    100000000000ULL,
    1000000000000ULL,
    10000000000000ULL,
    100000000000000ULL,
    1000000000000000ULL,
    10000000000000000ULL,
    100000000000000000ULL,
    1000000000000000000ULL,
    10000000000000000000ULL,
};

static void write_u64(uint64_t value)
{
    char buffer[32];
    int position = 0;
    int started = 0;
    for (int power = 19; power >= 0; --power) {
        int digit = 0;
        while (value >= decimal_powers[power]) {
            value -= decimal_powers[power];
            ++digit;
        }
        if (digit != 0 || started || power == 0) {
            buffer[position++] = (char)('0' + digit);
            started = 1;
        }
    }
    syscall_write(1, buffer, position);
}

#ifdef COLLECTIVE_TRACE_PHASES
static void trace_phase(void *context, uint64_t phase, uint64_t event)
{
    (void)context;
    write_str("COLLECTIVE_TRACE phase=");
    write_u64(phase);
    write_str(" event=");
    write_u64(event);
    write_str("\n");
}
#endif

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
    uint64_t page = collective_channel_page(source, destination);
    return (volatile struct collective_record *)(
        (uintptr_t)COLLECTIVE_MAILBOX_VADDR
        + page * COLLECTIVE_MAILBOX_PAGE_SIZE
        + phase * COLLECTIVE_CACHE_LINE_SIZE);
}

static volatile uint64_t *doorbell_slot(uint64_t source,
                                        uint64_t destination,
                                        uint64_t phase)
{
    uint64_t page = collective_channel_page(source, destination);
    return (volatile uint64_t *)((uintptr_t)COLLECTIVE_EVENT_ALIAS_VADDR
        + page * COLLECTIVE_MAILBOX_PAGE_SIZE
        + COLLECTIVE_DOORBELL_BASE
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
    volatile uint64_t *doorbell = doorbell_slot(source, destination, phase);
#ifndef COLLECTIVE_RECORD_READY_SIGNAL
    flush_line(doorbell);
#endif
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
        write_str("\n");
    }
    syscall_exit(0);
#else
    const uint64_t rank = DEFAULT_SHARD_ID;
    const struct collective_transport transport = {
        .context = (void *)0,
        .send = transport_send,
        .receive = transport_receive,
#ifdef COLLECTIVE_TRACE_PHASES
        .trace = trace_phase,
#else
        .trace = 0,
#endif
    };
    struct collective_result result;
    int rc = collective_run(rank, &transport, &result);
    if (rc != 0) {
        write_str("COLLECTIVE_" COLLECTIVE_LABEL " error=");
        write_u64((uint64_t)rc);
        write_str(" rank=");
        write_u64(rank);
        write_str("\n");
        syscall_exit(4);
    }
    uint64_t expected = collective_expected_checksum(rank);
    print_result(rank, &result, expected);
    uint64_t phases = collective_phase_count();
    syscall_exit(result.checksum == expected && result.sent == phases
                         && result.received == phases
                     ? 0
                     : 5);
#endif
}

/* The freestanding guest is entered directly by gem5.  Align the initial
 * stack before entering the C body so compiler-generated aligned accesses are
 * valid on every host count. */
__asm__(
    ".global _start\n"
    "_start:\n"
    "andq $-16, %rsp\n"
    "call collective_entry\n"
    "ud2\n");
