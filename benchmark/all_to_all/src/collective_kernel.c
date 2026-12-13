#include "collective_kernel.h"

static void copy_words(uint64_t destination[COLLECTIVE_PAYLOAD_WORDS],
                       const uint64_t source[COLLECTIVE_PAYLOAD_WORDS])
{
    for (uint64_t word = 0; word < COLLECTIVE_PAYLOAD_WORDS; ++word) {
        destination[word] = source[word];
    }
}

static int run_alltoall(uint64_t rank,
                        const struct collective_transport *transport,
                        struct collective_result *result)
{
    uint64_t blocks[TOTAL_SHARDS][COLLECTIVE_PAYLOAD_WORDS] = {{0}};
    for (uint64_t word = 0; word < COLLECTIVE_PAYLOAD_WORDS; ++word) {
        blocks[rank][word] = collective_alltoall_word(rank, rank, word);
    }

    for (uint64_t phase = 1; phase < TOTAL_SHARDS; ++phase) {
        uint64_t partner = rank ^ phase;
        uint64_t payload[COLLECTIVE_PAYLOAD_WORDS];
        for (uint64_t word = 0; word < COLLECTIVE_PAYLOAD_WORDS; ++word) {
            payload[word] = collective_alltoall_word(rank, partner, word);
        }
        uint64_t outgoing_item = (rank << 32) | partner;
        if (transport->send(transport->context, rank, partner, phase,
                            outgoing_item, payload) != 0) {
            return 30;
        }
        ++result->sent;
        if (transport->trace != 0) {
            transport->trace(transport->context, phase, 1ULL);
        }

        uint64_t expected_item = (partner << 32) | rank;
        struct collective_record snapshot;
        if (transport->receive(transport->context, partner, rank, phase,
                               expected_item, &snapshot) != 0) {
            return 31;
        }
        copy_words(blocks[partner], snapshot.payload);
        ++result->received;
        if (transport->trace != 0) {
            transport->trace(transport->context, phase, 2ULL);
        }
    }
    result->checksum = collective_hash_alltoall(rank, blocks);
    return 0;
}

int collective_run(uint64_t rank, const struct collective_transport *transport,
                   struct collective_result *result)
{
    result->sent = 0;
    result->received = 0;
    result->checksum = 0;
    return run_alltoall(rank, transport, result);
}
