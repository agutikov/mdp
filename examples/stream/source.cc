// The MDP use of the stream source: claim() hands out slots, the program writes its messages into them where the library
// sends them from, commit() sends them, and completed() says how they ended, as ranges of ids.
#include "stream.h"

#include "payload.h"

#include "mdp/batch.h"
#include "mdp/context.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstring>
#include <stdexcept>
#include <string>

namespace stream {

namespace {

constexpr size_t batch = 62; // what one send of the kernel takes of 1 KiB datagrams

} // namespace

delivered source(mdp::config cfg, const mdp::endpoint& to, uint64_t count, bool check)
{
    mdp::context ctx(cfg);
    ctx.start();
    // The sender of one peer: its slots, the ids of its messages and their outcomes.
    auto sender = ctx.open_sender(ctx.connect(to));
    if (!sender) {
        throw std::runtime_error("the context is stopping");
    }

    uint64_t committed = 0;
    uint64_t ended = 0;
    delivered result;
    std::array<mdp::completion, 32> ranges{};
    // Reads how messages ended; with a timeout, waits for the first.
    const auto read = [&](std::chrono::milliseconds timeout) {
        const size_t n = sender->completed(ranges, timeout);
        for (size_t i = 0; i < n; i++) {
            ended += ranges[i].count;
            result.messages += ranges[i].outcome == mdp::event_type::delivered ? ranges[i].count : 0;
        }
    };

    while (committed < count) {
        // Up to `batch` slots, each capacity() bytes (config::block_size), that nobody else writes or reads.
        const mdp::claim_result claim = sender->claim(std::min<uint64_t>(batch, count - committed));
        if (claim.status == mdp::send_status::queue_full) {
            read(std::chrono::milliseconds(100)); // room comes back with the outcomes read
            continue;
        }
        if (claim.status != mdp::send_status::ok) {
            throw std::runtime_error(std::string("claim: ") + mdp::to_string(claim.status));
        }
        uint64_t number = committed;
        for (mdp::send_slot& slot : claim.slots) {
            slot.size = static_cast<uint32_t>(sender->capacity());
            if (check) {
                fill(slot.data, slot.size, number); // the whole message
            } else {
                std::memcpy(slot.data, &number, sizeof number); // the rest of the slot is the application's to fill
            }
            number++;
        }
        // Sends the slots written; their ids are consecutive and are the library's.
        const mdp::commit_result done = sender->commit(claim.slots.size());
        if (done.status != mdp::send_status::ok) {
            throw std::runtime_error(std::string("commit: ") + mdp::to_string(done.status));
        }
        committed += done.count;
        read(std::chrono::milliseconds(0));
    }
    while (ended < count) {
        read(std::chrono::milliseconds(100));
    }
    result.sent = committed;
    return result;
}

} // namespace stream
