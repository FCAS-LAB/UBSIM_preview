#ifndef COLLECTIVE_PROTOCOL_H
#define COLLECTIVE_PROTOCOL_H

#include <stdint.h>

#ifndef TOTAL_SHARDS
#define TOTAL_SHARDS 2ULL
#endif

#ifndef COLLECTIVE_ROUNDS
#define COLLECTIVE_ROUNDS 1ULL
#endif

#if (defined(COLLECTIVE_ALLGATHER) + defined(COLLECTIVE_ALLREDUCE) + \
     defined(COLLECTIVE_ALLTOALL)) != 1
#error "define exactly one collective operation"
#endif

#define COLLECTIVE_PAYLOAD_WORDS 4ULL
#define COLLECTIVE_MAILBOX_VADDR 0x70000000ULL
#define COLLECTIVE_EVENT_ALIAS_VADDR 0x71000000ULL
#define COLLECTIVE_MAILBOX_PADDR 0x80000000ULL
#define COLLECTIVE_CACHE_LINE_SIZE 64ULL
#define COLLECTIVE_PHASE_SLOT_COUNT (COLLECTIVE_ROUNDS * TOTAL_SHARDS)
#define COLLECTIVE_DOORBELL_PAGE_SIZE 0x1000ULL
#define COLLECTIVE_RECORD_BASE_OFFSET 0ULL
#define COLLECTIVE_CHANNEL_PAGE_COUNT \
    (COLLECTIVE_ROUNDS * TOTAL_SHARDS * TOTAL_SHARDS)
#define COLLECTIVE_MAILBOX_PAGE_SIZE COLLECTIVE_DOORBELL_PAGE_SIZE
#define COLLECTIVE_MAILBOX_SIZE \
    (COLLECTIVE_CHANNEL_PAGE_COUNT * COLLECTIVE_MAILBOX_PAGE_SIZE)
#define COLLECTIVE_RECV_WAIT_VADDR \
    (COLLECTIVE_MAILBOX_VADDR + COLLECTIVE_MAILBOX_SIZE)
#define COLLECTIVE_RECORD_READY 0x434f4c4c5f524459ULL
#define COLLECTIVE_MAX_PHASES (TOTAL_SHARDS - 1ULL)
#define COLLECTIVE_MAX_PHASE_KEY (COLLECTIVE_PHASE_SLOT_COUNT - 1ULL)

#if defined(COLLECTIVE_ALLGATHER)
#define COLLECTIVE_OP_ID 1ULL
#define COLLECTIVE_LABEL "ALLGATHER"
#elif defined(COLLECTIVE_ALLREDUCE)
#define COLLECTIVE_OP_ID 2ULL
#define COLLECTIVE_LABEL "ALLREDUCE"
#else
#define COLLECTIVE_OP_ID 3ULL
#define COLLECTIVE_LABEL "ALLTOALL"
#endif

_Static_assert(TOTAL_SHARDS == 2ULL || TOTAL_SHARDS == 4ULL
                   || TOTAL_SHARDS == 8ULL,
               "collective benchmark supports H2/H4/H8");
_Static_assert(COLLECTIVE_MAX_PHASES <= 8ULL,
               "doorbell table occupies one cache line");
_Static_assert(COLLECTIVE_ROUNDS >= 1ULL,
               "collective benchmark requires at least one round");
_Static_assert(COLLECTIVE_MAX_PHASE_KEY < 0xffffffffULL,
               "phase key must fit in the record source_phase field");

struct collective_record {
    uint64_t flag;
    uint64_t source_phase;
    uint64_t item;
    uint64_t payload[COLLECTIVE_PAYLOAD_WORDS];
    uint64_t checksum;
};

_Static_assert(sizeof(struct collective_record) == COLLECTIVE_CACHE_LINE_SIZE,
               "a collective record must occupy one cache line");

static inline uint64_t collective_mix64(uint64_t value)
{
    value ^= value >> 33;
    value *= 0xff51afd7ed558ccdULL;
    value ^= value >> 33;
    value *= 0xc4ceb9fe1a85ec53ULL;
    return value ^ (value >> 33);
}

static inline uint64_t collective_channel_page(uint64_t source,
                                                uint64_t destination)
{
    return source * TOTAL_SHARDS + destination;
}

static inline uint64_t collective_channel_page_for_phase(
    uint64_t source, uint64_t destination, uint64_t phase)
{
    uint64_t round = phase / TOTAL_SHARDS;
    return round * TOTAL_SHARDS * TOTAL_SHARDS
           + source * TOTAL_SHARDS + destination;
}

static inline uint64_t collective_doorbell_value_count(uint64_t phase,
                                                       uint64_t count)
{
    return (phase << 32) | count;
}

static inline uint64_t collective_doorbell_value(uint64_t phase)
{
    return collective_doorbell_value_count(phase, 1ULL);
}

static inline uint64_t collective_doorbell_phase(uint64_t value)
{
    return value >> 32;
}

static inline uint64_t collective_doorbell_count(uint64_t value)
{
    return value & 0xffffffffULL;
}

static inline uint64_t collective_phase_key(uint64_t round, uint64_t phase)
{
    return round * TOTAL_SHARDS + phase;
}

static inline uint64_t collective_doorbell_slot_phase(uint64_t phase)
{
    return phase % TOTAL_SHARDS;
}

static inline uint64_t collective_rank_word(uint64_t rank, uint64_t word)
{
    return collective_mix64((rank + 1ULL) * 0x9e3779b97f4a7c15ULL
                            ^ (word + 11ULL) * 0x94d049bb133111ebULL);
}

static inline uint64_t collective_alltoall_word(uint64_t source,
                                                uint64_t destination,
                                                uint64_t word)
{
    return collective_mix64((source + 3ULL) * 0xd1b54a32d192ed03ULL
                            ^ (destination + 5ULL) * 0x517cc1b727220a95ULL
                            ^ (word + 7ULL) * 0x9e3779b97f4a7c15ULL);
}

static inline uint64_t collective_record_checksum(
    uint64_t source, uint64_t phase, uint64_t item,
    const uint64_t payload[COLLECTIVE_PAYLOAD_WORDS])
{
    uint64_t hash = 1469598103934665603ULL;
    hash = (hash ^ COLLECTIVE_OP_ID) * 1099511628211ULL;
    hash = (hash ^ source) * 1099511628211ULL;
    hash = (hash ^ phase) * 1099511628211ULL;
    hash = (hash ^ item) * 1099511628211ULL;
    for (uint64_t word = 0; word < COLLECTIVE_PAYLOAD_WORDS; ++word) {
        hash = (hash ^ payload[word]) * 1099511628211ULL;
    }
    return hash;
}

static inline uint64_t collective_hash_allgather(
    const uint64_t blocks[TOTAL_SHARDS][COLLECTIVE_PAYLOAD_WORDS])
{
    uint64_t hash = 1469598103934665603ULL;
    hash = (hash ^ COLLECTIVE_OP_ID) * 1099511628211ULL;
    for (uint64_t source = 0; source < TOTAL_SHARDS; ++source) {
        hash = (hash ^ source) * 1099511628211ULL;
        for (uint64_t word = 0; word < COLLECTIVE_PAYLOAD_WORDS; ++word) {
            hash = (hash ^ blocks[source][word]) * 1099511628211ULL;
        }
    }
    return hash;
}

static inline uint64_t collective_hash_allreduce(
    const uint64_t reduced[COLLECTIVE_PAYLOAD_WORDS])
{
    uint64_t hash = 1469598103934665603ULL;
    hash = (hash ^ COLLECTIVE_OP_ID) * 1099511628211ULL;
    for (uint64_t word = 0; word < COLLECTIVE_PAYLOAD_WORDS; ++word) {
        hash = (hash ^ reduced[word]) * 1099511628211ULL;
    }
    return hash;
}

static inline uint64_t collective_hash_alltoall(
    uint64_t destination,
    const uint64_t blocks[TOTAL_SHARDS][COLLECTIVE_PAYLOAD_WORDS])
{
    uint64_t hash = 1469598103934665603ULL;
    hash = (hash ^ COLLECTIVE_OP_ID) * 1099511628211ULL;
    hash = (hash ^ destination) * 1099511628211ULL;
    for (uint64_t source = 0; source < TOTAL_SHARDS; ++source) {
        hash = (hash ^ source) * 1099511628211ULL;
        for (uint64_t word = 0; word < COLLECTIVE_PAYLOAD_WORDS; ++word) {
            hash = (hash ^ blocks[source][word]) * 1099511628211ULL;
        }
    }
    return hash;
}

static inline uint64_t collective_expected_checksum(uint64_t rank)
{
#if defined(COLLECTIVE_ALLGATHER)
    uint64_t blocks[TOTAL_SHARDS][COLLECTIVE_PAYLOAD_WORDS] = {{0}};
    for (uint64_t source = 0; source < TOTAL_SHARDS; ++source) {
        for (uint64_t word = 0; word < COLLECTIVE_PAYLOAD_WORDS; ++word) {
            blocks[source][word] = collective_rank_word(source, word);
        }
    }
    (void)rank;
    return collective_hash_allgather(blocks);
#elif defined(COLLECTIVE_ALLREDUCE)
    uint64_t reduced[COLLECTIVE_PAYLOAD_WORDS] = {0};
    for (uint64_t source = 0; source < TOTAL_SHARDS; ++source) {
        for (uint64_t word = 0; word < COLLECTIVE_PAYLOAD_WORDS; ++word) {
            reduced[word] += collective_rank_word(source, word);
        }
    }
    (void)rank;
    return collective_hash_allreduce(reduced);
#else
    uint64_t blocks[TOTAL_SHARDS][COLLECTIVE_PAYLOAD_WORDS] = {{0}};
    for (uint64_t source = 0; source < TOTAL_SHARDS; ++source) {
        for (uint64_t word = 0; word < COLLECTIVE_PAYLOAD_WORDS; ++word) {
            blocks[source][word] =
                collective_alltoall_word(source, rank, word);
        }
    }
    return collective_hash_alltoall(rank, blocks);
#endif
}

static inline uint64_t collective_phase_count(void)
{
#if defined(COLLECTIVE_ALLREDUCE)
    uint64_t phases = 0;
    for (uint64_t mask = 1; mask < TOTAL_SHARDS; mask <<= 1) {
        ++phases;
    }
    return phases;
#else
    return TOTAL_SHARDS - 1ULL;
#endif
}

#endif
