// The sending half of a stream of messages over the batch calls (mdp/batch.h): the messages are written where the
// library sends them from, many to a call, and their outcomes are read as ranges of ids. Each message is one datagram
// (block_size, 1 KiB at the defaults) and begins with its number. Exits with 0 when every one was delivered.
//
//   stream_source <sink ip> <sink port> <count>
#include "mdp/batch.h"
#include "mdp/context.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace {

constexpr size_t batch = 62; // what one send of the kernel takes of 1 KiB datagrams

} // namespace

int main(int argc, char* argv[])
{
    if (argc < 4) {
        std::fprintf(stderr, "usage: %s <sink ip> <sink port> <count>\n", argv[0]);
        return 2;
    }
    try {
        mdp::config cfg;
        cfg.listen = mdp::resolve("127.0.0.1", "0");
        mdp::context ctx(cfg);
        ctx.start();
        auto sender = ctx.open_sender(ctx.connect(mdp::resolve(argv[1], argv[2])));
        if (!sender) {
            return 1;
        }

        const uint64_t count = std::strtoull(argv[3], nullptr, 10);
        uint64_t committed = 0;
        uint64_t ended = 0;
        uint64_t delivered = 0;
        std::array<mdp::completion, 32> ranges{};
        // Reads how messages ended; with a timeout, waits for the first.
        const auto read = [&](std::chrono::milliseconds timeout) {
            const size_t n = sender->completed(ranges, timeout);
            for (size_t i = 0; i < n; i++) {
                ended += ranges[i].count;
                delivered += ranges[i].outcome == mdp::event_type::delivered ? ranges[i].count : 0;
            }
        };

        while (committed < count) {
            const mdp::claim_result claim = sender->claim(std::min<uint64_t>(batch, count - committed));
            if (claim.status == mdp::send_status::queue_full) {
                read(std::chrono::milliseconds(100)); // room comes back with the outcomes read
                continue;
            }
            if (claim.status != mdp::send_status::ok) {
                std::fprintf(stderr, "claim: %s\n", mdp::to_string(claim.status));
                return 1;
            }
            uint64_t number = committed;
            for (mdp::send_slot& slot : claim.slots) {
                std::memcpy(slot.data, &number, sizeof(number)); // the rest of the slot is the application's to fill
                slot.size = static_cast<uint32_t>(sender->capacity());
                number++;
            }
            const mdp::commit_result done = sender->commit(claim.slots.size());
            if (done.status != mdp::send_status::ok) {
                std::fprintf(stderr, "commit: %s\n", mdp::to_string(done.status));
                return 1;
            }
            committed += done.count;
            read(std::chrono::milliseconds(0));
        }
        while (ended < count) {
            read(std::chrono::milliseconds(100));
        }
        std::printf("delivered %llu of %llu messages\n",
                    static_cast<unsigned long long>(delivered),
                    static_cast<unsigned long long>(count));
        return delivered == count ? 0 : 1;
    } catch (const std::exception& e) {
        std::fprintf(stderr, "stream_source: %s\n", e.what());
        return 1;
    }
}
