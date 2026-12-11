#ifndef MOE_DISPATCH_PROTOCOL_H
#define MOE_DISPATCH_PROTOCOL_H

#include <stdint.h>

/* Small H2 discovery workload. It validates protocol mechanics, not performance. */
#ifndef MOE_GLOBAL_TOKENS
#ifndef MOE_GLOBAL_TOKENS
#define MOE_GLOBAL_TOKENS 16ULL
#endif
#endif
#define MOE_TOPK 2ULL
#define MOE_GLOBAL_EXPERTS 4ULL
#define MOE_PAYLOAD_WORDS 4ULL
#define MOE_REMOTE_RECORDS_PER_SOURCE 8ULL

#define MOE_MAILBOX_VADDR 0x70000000ULL
#ifndef MOE_EVENT_ALIAS_VADDR
#define MOE_EVENT_ALIAS_VADDR 0x7C000000ULL
#endif
#ifndef MOE_ROUNDS
#define MOE_ROUNDS 1ULL
#endif
#define MOE_MAILBOX_PAGE_SIZE 0x1000ULL
#ifdef MOE_PAIR_LAYOUT
#define MOE_MAILBOX_SIZE (TOTAL_SHARDS * TOTAL_SHARDS * MOE_ROUNDS * MOE_MAILBOX_PAGE_SIZE)
#else
#define MOE_MAILBOX_SIZE (2ULL * MOE_MAILBOX_PAGE_SIZE)
#endif
#define MOE_RECV_WAIT_VADDR (MOE_MAILBOX_VADDR + MOE_MAILBOX_SIZE)
#define MOE_RECV_WAIT_SIZE 0x1000ULL
#define MOE_TOTAL_MAP_SIZE (MOE_MAILBOX_SIZE + MOE_RECV_WAIT_SIZE)
#define MOE_CACHE_LINE_SIZE 64ULL
#define MOE_RECORDS_PER_CHANNEL \
    ((MOE_MAILBOX_PAGE_SIZE - MOE_CACHE_LINE_SIZE) / MOE_CACHE_LINE_SIZE)
#define MOE_RECORD_READY 0x4d4f455f52454144ULL
#define MOE_DOORBELL_EPOCH 1ULL

struct moe_dispatch_record {
    uint64_t flag;
    uint64_t source_token;
    uint64_t expert_route;
    uint64_t payload[MOE_PAYLOAD_WORDS];
    uint64_t checksum;
};

_Static_assert(sizeof(struct moe_dispatch_record) == MOE_CACHE_LINE_SIZE,
               "a dispatch record must occupy one cache line");

static inline uint64_t moe_channel_page(uint64_t source,
                                        uint64_t destination,
                                        uint64_t ranks)
{
    return source * ranks + destination;
}

static inline uint64_t moe_doorbell_value(uint64_t epoch, uint64_t count)
{
    return (epoch << 32) | (count & 0xffffffffULL);
}

static inline uint64_t moe_doorbell_epoch(uint64_t value)
{
    return value >> 32;
}

static inline uint64_t moe_doorbell_count(uint64_t value)
{
    return value & 0xffffffffULL;
}

static inline uint64_t moe_mix64(uint64_t value)
{
    value ^= value >> 33;
    value *= 0xff51afd7ed558ccdULL;
    value ^= value >> 33;
    value *= 0xc4ceb9fe1a85ec53ULL;
    return value ^ (value >> 33);
}

static inline uint64_t moe_token_begin(uint64_t rank, uint64_t ranks)
{
    return (MOE_GLOBAL_TOKENS * rank) / ranks;
}

static inline uint64_t moe_token_end(uint64_t rank, uint64_t ranks)
{
    return (MOE_GLOBAL_TOKENS * (rank + 1ULL)) / ranks;
}

static inline uint64_t moe_expert_for(uint64_t token, uint64_t route)
{
    return (token * 3ULL + route + 1ULL) % MOE_GLOBAL_EXPERTS;
}

static inline uint64_t moe_owner_for(uint64_t expert, uint64_t ranks)
{
    return expert % ranks;
}

static inline uint64_t moe_payload_word(uint64_t token, uint64_t route,
                                        uint64_t word)
{
    return moe_mix64((token + 1ULL) * 0x9e3779b97f4a7c15ULL
                     ^ (route + 7ULL) * 0xd1b54a32d192ed03ULL
                     ^ (word + 11ULL) * 0x94d049bb133111ebULL);
}

static inline uint64_t moe_record_checksum(uint64_t source, uint64_t token,
                                           uint64_t expert, uint64_t route,
                                           const uint64_t payload[MOE_PAYLOAD_WORDS])
{
    uint64_t hash = 1469598103934665603ULL;
    hash = (hash ^ source) * 1099511628211ULL;
    hash = (hash ^ token) * 1099511628211ULL;
    hash = (hash ^ expert) * 1099511628211ULL;
    hash = (hash ^ route) * 1099511628211ULL;
    for (uint64_t word = 0; word < MOE_PAYLOAD_WORDS; ++word) {
        hash = (hash ^ payload[word]) * 1099511628211ULL;
    }
    return hash;
}

static inline uint64_t moe_route_checksum(uint64_t source, uint64_t token,
                                          uint64_t expert, uint64_t route)
{
    uint64_t payload[MOE_PAYLOAD_WORDS];
    for (uint64_t word = 0; word < MOE_PAYLOAD_WORDS; ++word) {
        payload[word] = moe_payload_word(token, route, word);
    }
    return moe_record_checksum(source, token, expert, route, payload);
}

static inline uint64_t moe_expected_received_count(uint64_t destination,
                                                    uint64_t ranks)
{
    uint64_t count = 0;
    for (uint64_t source = 0; source < ranks; ++source) {
        if (source == destination) { continue; }
        for (uint64_t token = moe_token_begin(source, ranks);
             token < moe_token_end(source, ranks); ++token) {
            for (uint64_t route = 0; route < MOE_TOPK; ++route) {
                if (moe_owner_for(moe_expert_for(token, route), ranks) == destination) {
                    ++count;
                }
            }
        }
    }
    return count;
}

static inline uint64_t moe_expected_sent_count(uint64_t source,
                                               uint64_t ranks)
{
    uint64_t count = 0;
    for (uint64_t token = moe_token_begin(source, ranks);
         token < moe_token_end(source, ranks); ++token) {
        for (uint64_t route = 0; route < MOE_TOPK; ++route) {
            uint64_t destination = moe_owner_for(moe_expert_for(token, route), ranks);
            if (destination != source) { ++count; }
        }
    }
    return count;
}

static inline uint64_t moe_expected_transfer_count(uint64_t source,
                                                   uint64_t destination,
                                                   uint64_t ranks)
{
    uint64_t count = 0;
    for (uint64_t token = moe_token_begin(source, ranks);
         token < moe_token_end(source, ranks); ++token) {
        for (uint64_t route = 0; route < MOE_TOPK; ++route) {
            if (moe_owner_for(moe_expert_for(token, route), ranks) == destination) {
                ++count;
            }
        }
    }
    return count;
}

static inline uint64_t moe_expected_rank_checksum(uint64_t destination,
                                                   uint64_t ranks)
{
    uint64_t total = 0;
    for (uint64_t source = 0; source < ranks; ++source) {
        for (uint64_t token = moe_token_begin(source, ranks);
             token < moe_token_end(source, ranks); ++token) {
            for (uint64_t route = 0; route < MOE_TOPK; ++route) {
                uint64_t expert = moe_expert_for(token, route);
                if (moe_owner_for(expert, ranks) == destination) {
                    total += moe_route_checksum(source, token, expert, route);
                }
            }
        }
    }
    return total;
}

static inline uint64_t moe_expected_transfer_checksum(uint64_t source,
                                                       uint64_t destination,
                                                       uint64_t ranks)
{
    uint64_t total = 0;
    for (uint64_t token = moe_token_begin(source, ranks);
         token < moe_token_end(source, ranks); ++token) {
        for (uint64_t route = 0; route < MOE_TOPK; ++route) {
            uint64_t expert = moe_expert_for(token, route);
            if (moe_owner_for(expert, ranks) == destination) {
                total += moe_route_checksum(source, token, expert, route);
            }
        }
    }
    return total;
}

static inline int moe_record_valid(const struct moe_dispatch_record *record,
                                   uint64_t expected_source)
{
    uint64_t source = record->source_token >> 32;
    uint64_t token = record->source_token & 0xffffffffULL;
    uint64_t expert = record->expert_route >> 32;
    uint64_t route = record->expert_route & 0xffffffffULL;
    return record->flag == MOE_RECORD_READY && source == expected_source
           && record->checksum == moe_record_checksum(
               source, token, expert, route, record->payload);
}

#endif
