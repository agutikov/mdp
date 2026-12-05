// Test-only variant of the mdp_peer executable used by the invariance harness.
//
// Same arguments and the same printed output as mdp_peer, driven by environment
// variables so that nothing test-specific lives in the library or in mdp_peer:
//   MDP_HELPER_LOAD_MESSAGES  number of messages the generator sends
//   MDP_HELPER_IDLE_INSTANCES number of extra idle contexts (started, bound to
//                             an ephemeral loopback port, no traffic) living in
//                             the same process
#include "load_generator.h"
#include "mdp/context.h"
#include "state_printer.h"

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <thread>
#include <vector>

using namespace std::chrono_literals;

int main(int argc, const char* argv[])
{
    if (argc < 3) {
        fprintf(stderr, "Usage:\n\t %s listen_addr listen_port  [peer_addr peer_port]\n", argv[0]);
        return 1;
    }

    try {
        // MDP_HELPER_CONFIG: a configuration string (config::from_string) for the peer.
        mdp::config cfg = getenv("MDP_HELPER_CONFIG") ? mdp::config::from_string(getenv("MDP_HELPER_CONFIG")) : mdp::config();
        cfg.listen = mdp::resolve(argv[1], argv[2]);
        int64_t count = 1'000'000'000;
        if (const char* n = getenv("MDP_HELPER_LOAD_MESSAGES")) {
            count = strtoll(n, nullptr, 10);
        }

        std::vector<std::unique_ptr<mdp::context>> idle;
        int idle_count = getenv("MDP_HELPER_IDLE_INSTANCES") ? atoi(getenv("MDP_HELPER_IDLE_INSTANCES")) : 0;
        for (int i = 0; i < idle_count; i++) {
            mdp::config icfg;
            icfg.listen = mdp::resolve("127.0.0.1", "0");
            idle.push_back(std::make_unique<mdp::context>(icfg));
            idle.back()->start();
        }

        printf("sizeof(endpoint) = %d\n", (int)sizeof(cfg.listen));

        mdp::context ctx(cfg);
        ctx.start();

        std::atomic<bool> stop{ false };
        std::thread drain([&] { drain_received(ctx, stop); });
        std::thread load;
        if (argc == 5) {
            mdp::peer_id target = ctx.connect(mdp::resolve(argv[3], argv[4]));
            load = std::thread([&, target] { generate_load(ctx, target, count, 1024, stop); });
        }

        peer::state_printer printer;
        while (!ctx.failed()) {
            printer.print(ctx.stats_snapshot());
            std::this_thread::sleep_for(1s);
        }
        stop = true;
        ctx.stop();
        drain.join();
        if (load.joinable()) {
            load.join();
        }
        fprintf(stderr, "helper_peer: %s\n", ctx.last_error()->message.c_str());
        return 1;
    } catch (const std::exception& e) {
        fprintf(stderr, "helper_peer: %s\n", e.what());
        return 1;
    }
}
