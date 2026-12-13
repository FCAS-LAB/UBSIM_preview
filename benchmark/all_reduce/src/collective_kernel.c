#include "collective_kernel.h"

static int run_allreduce(uint64_t rank,
                         const struct collective_transport *transport,
                         struct collective_result *result)
{
    uint64_t reduced[COLLECTIVE_PAYLOAD_WORDS];
    for (uint64_t word = 0; word < COLLECTIVE_PAYLOAD_WORDS; ++word) {
        reduced[word] = collective_rank_word(rank, word);
    }

    uint64_t phase = 1;
    for (uint64_t mask = 1; mask < TOTAL_SHARDS; mask <<= 1, ++phase) {
        uint64_t partner = rank ^ mask;
        if (transport->send(transport->context, rank, partner, phase,
                            mask, reduced) != 0) {
            return 20;
        }
        ++result->sent;

        struct collective_record snapshot;
        if (transport->receive(transport->context, partner, rank, phase,
                               mask, &snapshot) != 0) {
            return 21;
        }
        for (uint64_t word = 0; word < COLLECTIVE_PAYLOAD_WORDS; ++word) {
            reduced[word] += snapshot.payload[word];
        }
        ++result->received;
    }
    result->checksum = collective_hash_allreduce(reduced);
    return 0;
}

int collective_run(uint64_t rank, const struct collective_transport *transport,
                   struct collective_result *result)
{
    result->sent = 0;
    result->received = 0;
    result->checksum = 0;
    return run_allreduce(rank, transport, result);
}
