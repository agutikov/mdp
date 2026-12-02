#include "load_generator.h"
#include "mdp/context.h"
#include "state_printer.h"

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <thread>

using namespace std::chrono_literals;

// Number of messages the generator sends; MDP_PEER_LOAD_MESSAGES overrides it
// (the invariance harness uses a fixed count).
static int64_t load_messages()
{
    const char* n = getenv("MDP_PEER_LOAD_MESSAGES");
    return n ? strtoll(n, nullptr, 10) : 1'000'000'000;
}

int main(int argc, const char* argv[])
{
    if (argc < 3) {
        fprintf(stderr, "Usage:\n\t %s listen_addr listen_port  [peer_addr peer_port]\n", argv[0]);
        exit(1);
    }

    try {
        mdp::config cfg;
        if (const char* level = getenv("MDP_LOG_LEVEL")) {
            cfg.log.level = mdp::parse_log_level(level);
        }
        cfg.listen = mdp::resolve(argv[1], argv[2]);

        printf("sizeof(endpoint) = %d\n", (int)sizeof(cfg.listen));

        mdp::context ctx(cfg);
        ctx.start();

        std::atomic<bool> stop{ false };
        std::thread drain([&] { drain_received(ctx, stop); });
        std::thread load;
        if (argc == 5) {
            mdp::peer_id target = ctx.connect(mdp::resolve(argv[3], argv[4]));
            load = std::thread([&, target] { generate_load(ctx, target, load_messages(), 1024, stop); });
        }

        state_printer printer;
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
        fprintf(stderr, "mdp_peer: %s\n", ctx.last_error()->message.c_str());
        return 1;
    } catch (const std::exception& e) {
        fprintf(stderr, "mdp_peer: %s\n", e.what());
        return 1;
    }
}
