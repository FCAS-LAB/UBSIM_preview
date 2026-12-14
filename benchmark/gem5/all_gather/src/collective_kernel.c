#include "collective_kernel.h"

static void copy_words(uint64_t destination[COLLECTIVE_PAYLOAD_WORDS],
                       const uint64_t source[COLLECTIVE_PAYLOAD_WORDS])
{
    for (uint64_t word = 0; word < COLLECTIVE_PAYLOAD_WORDS; ++word) {
        destination[word] = source[word];
    }
}

static int run_allgather(uint64_t rank,
                         const struct collective_transport *transport,
                         struct collective_result *result)
{
    uint64_t blocks[TOTAL_SHARDS][COLLECTIVE_PAYLOAD_WORDS] = {{0}};
    for (uint64_t word = 0; word < COLLECTIVE_PAYLOAD_WORDS; ++word) {
        blocks[rank][word] = collective_rank_word(rank, word);
    }

    const uint64_t left = (rank + TOTAL_SHARDS - 1ULL) % TOTAL_SHARDS;
    const uint64_t right = (rank + 1ULL) % TOTAL_SHARDS;
    uint64_t outgoing_item = rank;
    for (uint64_t phase = 1; phase < TOTAL_SHARDS; ++phase) {
        if (transport->send(transport->context, rank, right, phase,
                            outgoing_item, blocks[outgoing_item]) != 0) {
            return 10;
        }
        ++result->sent;

        uint64_t expected_item =
            (rank + TOTAL_SHARDS - phase) % TOTAL_SHARDS;
        struct collective_record snapshot;
        if (transport->receive(transport->context, left, rank, phase,
                               expected_item, &snapshot) != 0) {
            return 11;
        }
        copy_words(blocks[expected_item], snapshot.payload);
        outgoing_item = expected_item;
        ++result->received;
    }
    result->checksum = collective_hash_allgather(blocks);
    return 0;
}

int collective_run(uint64_t rank, const struct collective_transport *transport,
                   struct collective_result *result)
{
    result->sent = 0;
    result->received = 0;
    result->checksum = 0;
    return run_allgather(rank, transport, result);
}
