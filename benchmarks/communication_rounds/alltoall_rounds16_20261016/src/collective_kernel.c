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

static int run_alltoall(uint64_t rank,
                        const struct collective_transport *transport,
                        struct collective_result *result)
{
    uint64_t blocks[TOTAL_SHARDS][COLLECTIVE_PAYLOAD_WORDS] = {{0}};
    for (uint64_t word = 0; word < COLLECTIVE_PAYLOAD_WORDS; ++word) {
        blocks[rank][word] = collective_alltoall_word(rank, rank, word);
    }

    for (uint64_t round = 0; round < COLLECTIVE_ROUNDS; ++round) {
        for (uint64_t phase = 1; phase < TOTAL_SHARDS; ++phase) {
            uint64_t phase_key = collective_phase_key(round, phase);
            uint64_t partner = rank ^ phase;
            uint64_t payload[COLLECTIVE_PAYLOAD_WORDS];
            for (uint64_t word = 0; word < COLLECTIVE_PAYLOAD_WORDS; ++word) {
                payload[word] = collective_alltoall_word(rank, partner, word);
            }
            uint64_t outgoing_item = (round << 48) | (rank << 32) | partner;
            if (transport->send(transport->context, rank, partner, phase_key,
                                outgoing_item, payload) != 0) {
                return 30;
            }
            ++result->sent;

            uint64_t expected_item = (round << 48) | (partner << 32) | rank;
            struct collective_record snapshot;
            if (transport->receive(transport->context, partner, rank,
                                   phase_key, expected_item, &snapshot) != 0) {
                return 31;
            }
            copy_words(blocks[partner], snapshot.payload);
            ++result->received;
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
#if defined(COLLECTIVE_ALLGATHER)
    return run_allgather(rank, transport, result);
#elif defined(COLLECTIVE_ALLREDUCE)
    return run_allreduce(rank, transport, result);
#else
    return run_alltoall(rank, transport, result);
#endif
}
