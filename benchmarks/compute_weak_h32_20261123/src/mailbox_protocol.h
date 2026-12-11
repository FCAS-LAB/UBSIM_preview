#ifndef ALIGNED_MAILBOX_PROTOCOL_H
#define ALIGNED_MAILBOX_PROTOCOL_H

#include <stdint.h>

#define MAILBOX_VADDR 0x70000000ULL
#define MAILBOX_SIZE 0x1000ULL
#define CACHE_LINE_SIZE 64ULL
#define FLAG_EMPTY 0ULL
#define FLAG_READY 0x414c49474e524459ULL

struct aligned_slot {
    uint64_t flag;
    uint64_t shard_id;
    uint64_t range_begin;
    uint64_t range_end;
    uint64_t partial;
    uint64_t checksum;
    uint64_t reserved0;
    uint64_t reserved1;
};

_Static_assert(sizeof(struct aligned_slot) == CACHE_LINE_SIZE,
               "aligned_slot must be one cache line");

static inline uint64_t aligned_slot_checksum(uint64_t shard_id,
                                             uint64_t range_begin,
                                             uint64_t range_end,
                                             uint64_t partial)
{
    uint64_t hash = 1469598103934665603ULL;
    hash = (hash ^ shard_id) * 1099511628211ULL;
    hash = (hash ^ range_begin) * 1099511628211ULL;
    hash = (hash ^ range_end) * 1099511628211ULL;
    hash = (hash ^ partial) * 1099511628211ULL;
    return hash;
}

static inline int aligned_slot_valid(const struct aligned_slot *slot)
{
    return slot->flag == FLAG_READY &&
           slot->checksum == aligned_slot_checksum(
               slot->shard_id, slot->range_begin,
               slot->range_end, slot->partial);
}

#endif
