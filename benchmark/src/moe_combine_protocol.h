#ifndef MOE_COMBINE_PROTOCOL_H
#define MOE_COMBINE_PROTOCOL_H

#include "moe_dispatch_protocol.h"

static inline uint64_t moe_combine_payload_word(uint64_t token,
                                                uint64_t expert,
                                                uint64_t route,
                                                uint64_t word)
{
    return moe_mix64(moe_payload_word(token, route, word)
                     ^ (expert + 1ULL) * 0x517cc1b727220a95ULL);
}

static inline uint64_t moe_combine_record_checksum(
    uint64_t token_owner, uint64_t token, uint64_t expert, uint64_t route,
    const uint64_t payload[MOE_PAYLOAD_WORDS])
{
    return moe_record_checksum(token_owner, token, expert, route, payload);
}

static inline uint64_t moe_combine_transfer_count(uint64_t expert_owner,
                                                  uint64_t token_owner,
                                                  uint64_t ranks)
{
    uint64_t count = 0;
    for (uint64_t token = moe_token_begin(token_owner, ranks);
         token < moe_token_end(token_owner, ranks); ++token) {
        for (uint64_t route = 0; route < MOE_TOPK; ++route) {
            uint64_t expert = moe_expert_for(token, route);
            if (moe_owner_for(expert, ranks) == expert_owner) { ++count; }
        }
    }
    return count;
}

static inline uint64_t moe_combine_expected_sent_count(uint64_t expert_owner,
                                                       uint64_t ranks)
{
    uint64_t count = 0;
    for (uint64_t token_owner = 0; token_owner < ranks; ++token_owner) {
        if (token_owner != expert_owner) {
            count += moe_combine_transfer_count(expert_owner, token_owner, ranks);
        }
    }
    return count;
}

static inline uint64_t moe_combine_expected_received_count(uint64_t token_owner,
                                                           uint64_t ranks)
{
    uint64_t count = 0;
    for (uint64_t expert_owner = 0; expert_owner < ranks; ++expert_owner) {
        if (expert_owner != token_owner) {
            count += moe_combine_transfer_count(expert_owner, token_owner, ranks);
        }
    }
    return count;
}

static inline uint64_t moe_combine_reduced_checksum(
    uint64_t token_owner,
    const uint64_t reduced[MOE_GLOBAL_TOKENS][MOE_PAYLOAD_WORDS],
    uint64_t ranks)
{
    uint64_t hash = 1469598103934665603ULL;
    for (uint64_t token = moe_token_begin(token_owner, ranks);
         token < moe_token_end(token_owner, ranks); ++token) {
        hash = (hash ^ token) * 1099511628211ULL;
        for (uint64_t word = 0; word < MOE_PAYLOAD_WORDS; ++word) {
            hash = (hash ^ reduced[token][word]) * 1099511628211ULL;
        }
    }
    return hash;
}

static inline uint64_t moe_combine_expected_rank_checksum(uint64_t token_owner,
                                                          uint64_t ranks)
{
    if (MOE_GLOBAL_TOKENS == ranks * 4ULL
        && MOE_GLOBAL_EXPERTS == ranks) {
        uint64_t hash = 1469598103934665603ULL;
        for (uint64_t token = token_owner * 4ULL;
             token < token_owner * 4ULL + 4ULL; ++token) {
            hash = (hash ^ token) * 1099511628211ULL;
            for (uint64_t word = 0; word < MOE_PAYLOAD_WORDS; ++word) {
                uint64_t reduced = 0;
                for (uint64_t route = 0; route < MOE_TOPK; ++route) {
                    uint64_t expert = moe_expert_for(token, route);
                    reduced += moe_combine_payload_word(token, expert, route, word);
                }
                hash = (hash ^ reduced) * 1099511628211ULL;
            }
        }
        return hash;
    }

    uint64_t reduced[MOE_GLOBAL_TOKENS][MOE_PAYLOAD_WORDS] = {{0}};
    for (uint64_t token = moe_token_begin(token_owner, ranks);
         token < moe_token_end(token_owner, ranks); ++token) {
        for (uint64_t route = 0; route < MOE_TOPK; ++route) {
            uint64_t expert = moe_expert_for(token, route);
            for (uint64_t word = 0; word < MOE_PAYLOAD_WORDS; ++word) {
                reduced[token][word] +=
                    moe_combine_payload_word(token, expert, route, word);
            }
        }
    }
    return moe_combine_reduced_checksum(token_owner, reduced, ranks);
}

#endif
