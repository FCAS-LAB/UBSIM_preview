#ifndef COLLECTIVE_KERNEL_H
#define COLLECTIVE_KERNEL_H

#include "collective_protocol.h"

struct collective_transport {
    void *context;
    int (*send)(void *context, uint64_t source, uint64_t destination,
                uint64_t phase, uint64_t item,
                const uint64_t payload[COLLECTIVE_PAYLOAD_WORDS]);
    int (*receive)(void *context, uint64_t source, uint64_t destination,
                   uint64_t phase, uint64_t expected_item,
                   struct collective_record *snapshot);
    void (*trace)(void *context, uint64_t phase, uint64_t event);
};

struct collective_result {
    uint64_t sent;
    uint64_t received;
    uint64_t checksum;
};

int collective_run(uint64_t rank, const struct collective_transport *transport,
                   struct collective_result *result);

#endif
