// The receiving half: takes views of the received messages (mdp/batch.h), reads each where the library put it and
// releases them. Checks that every number from 0 to count - 1 arrives once. Messages arrive in the order received,
// not in that of their numbers.
//
//   stream_sink <listen ip> <listen port> <count>
#include "mdp/batch.h"
#include "mdp/context.h"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

int main(int argc, char* argv[])
{
    if (argc < 4) {
        std::fprintf(stderr, "usage: %s <listen ip> <listen port> <count>\n", argv[0]);
        return 2;
    }
    try {
        mdp::config cfg;
        cfg.listen = mdp::resolve(argv[1], argv[2]);
        mdp::context ctx(cfg);
        ctx.start();
        auto receiver = ctx.open_receiver();
        if (!receiver) {
            return 1;
        }
        std::printf("stream sink on %s\n", mdp::to_string(ctx.local_endpoint()).c_str());
        std::fflush(stdout);

        const uint64_t count = std::strtoull(argv[3], nullptr, 10);
        std::vector<bool> seen(count, false);
        uint64_t received = 0;
        uint64_t wrong = 0;
        while (received < count) {
            const auto views = receiver->take(256, std::chrono::seconds(10));
            if (views.empty()) {
                break; // the source is gone
            }
            for (const mdp::received_view& view : views) {
                uint64_t number = 0;
                if (view.payload.size() >= sizeof(number)) {
                    std::memcpy(&number, view.payload.data(), sizeof(number));
                }
                if (view.payload.size() < sizeof(number) || number >= count || seen[number]) {
                    wrong++;
                    continue;
                }
                seen[number] = true;
                received++;
            }
            receiver->release(views.size()); // the views' bytes are the library's again
        }
        std::printf("received %llu of %llu messages, %llu wrong or repeated\n",
                    static_cast<unsigned long long>(received),
                    static_cast<unsigned long long>(count),
                    static_cast<unsigned long long>(wrong));
        // The source learns the outcomes of the last messages: stop() sends the confirmations still owed.
        ctx.stop(std::chrono::seconds(5));
        return received == count && wrong == 0 ? 0 : 1;
    } catch (const std::exception& e) {
        std::fprintf(stderr, "stream_sink: %s\n", e.what());
        return 1;
    }
}
