// A minimal echo server: every message that arrives is sent back to the peer it
// came from. Prints the address it listens on, then runs until it has echoed
// the number of messages given as the optional third argument (default: forever).
//
//   echo_server <ip> <port> [messages]
#include "mdp/context.h"

#include <cstdio>
#include <cstdlib>
#include <thread>
#include <vector>

int main(int argc, char* argv[])
{
    if (argc < 3) {
        std::fprintf(stderr, "usage: %s <ip> <port> [messages]\n", argv[0]);
        return 2;
    }
    try {
        mdp::config cfg;
        cfg.listen = mdp::resolve(argv[1], argv[2]);
        mdp::context ctx(cfg);
        ctx.start();
        std::printf("echo server on %s\n", mdp::to_string(ctx.local_endpoint()).c_str());
        std::fflush(stdout);

        long limit = argc > 3 ? std::atol(argv[3]) : -1;
        long echoed = 0;
        std::vector<mdp::received_message> batch;
        while (!ctx.failed() && (limit < 0 || echoed < limit)) {
            batch.clear();
            ctx.receive(batch, 64, std::chrono::milliseconds(100));
            for (const auto& m : batch) {
                // The message came from m.peer; the reply goes to the same peer.
                ctx.send(m.peer, m.payload.cspan());
                echoed++;
            }
        }
        // Give the last replies time to leave: stop() does not drain.
        std::this_thread::sleep_for(std::chrono::milliseconds(200));
        std::printf("echoed %ld messages\n", echoed);
        return ctx.failed() ? 1 : 0;
    } catch (const std::exception& e) {
        std::fprintf(stderr, "echo_server: %s\n", e.what());
        return 1;
    }
}
