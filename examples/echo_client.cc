// A minimal echo client: sends `count` messages to an echo server, one at a
// time, and waits for each one to come back. The library retransmits what is
// lost, but this client waits only 200 ms for an echo: when none came by then it
// sends the same body again as a new message (5 sends in all), so the server may
// see a body more than once. Exits with 0 when every message was echoed.
//
//   echo_client <server ip> <server port> <count>
#include "mdp/context.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <span>
#include <string>
#include <thread>
#include <vector>

int main(int argc, char* argv[])
{
    if (argc < 4) {
        std::fprintf(stderr, "usage: %s <server ip> <server port> <count>\n", argv[0]);
        return 2;
    }
    try {
        mdp::config cfg;
        cfg.listen = mdp::resolve("127.0.0.1", "0");
        mdp::context ctx(cfg);
        ctx.start();
        mdp::peer_id server = ctx.connect(mdp::resolve(argv[1], argv[2]));

        int count = std::atoi(argv[3]);
        int echoed = 0;
        for (int i = 0; i < count; i++) {
            std::string body = "message " + std::to_string(i);
            mdp::buffer payload(std::as_bytes(std::span<const char>(body)));

            bool ok = false;
            for (int attempt = 0; attempt < 5 && !ok; attempt++) {
                if (ctx.send(server, payload.cspan()).status != mdp::send_status::ok) {
                    break;
                }
                std::vector<mdp::received_message> in;
                ctx.receive(in, 16, std::chrono::milliseconds(200));
                for (const auto& m : in) {
                    ok = ok || (std::ranges::equal(m.payload.cspan(), payload.cspan())); // anything else is an old duplicate
                }
            }
            if (!ok) {
                std::fprintf(stderr, "no echo for '%s'\n", body.c_str());
                return 1;
            }
            echoed++;
        }
        std::printf("echoed %d of %d messages\n", echoed, count);
        return echoed == count ? 0 : 1;
    } catch (const std::exception& e) {
        std::fprintf(stderr, "echo_client: %s\n", e.what());
        return 1;
    }
}
