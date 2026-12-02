#include "mdp/context.h"
#include "state_printer.h"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <thread>

using namespace std::chrono_literals;

int main(int argc, const char* argv[])
{
    if (argc < 2) {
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

        if (argc == 5) {
            cfg.load_target = mdp::resolve(argv[3], argv[4]);
        }

        mdp::context ctx(cfg);
        ctx.start();

        state_printer printer;
        while (!ctx.failed()) {
            printer.print(ctx.stats_snapshot());
            std::this_thread::sleep_for(1s);
        }

        fprintf(stderr, "mdp_peer: %s\n", ctx.last_error()->message.c_str());
        return 1;
    } catch (const std::exception& e) {
        fprintf(stderr, "mdp_peer: %s\n", e.what());
        return 1;
    }
}
