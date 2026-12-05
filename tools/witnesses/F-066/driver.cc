// F-066 witness driver: one message, taken by the receiving application; how often the receiver sent a confirmation
// entry again in the next 3 s (peer_heartbeat_delay 10 ms), for several values of delivered_repeats.
#include "mdp/context.h"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <span>
#include <string>
#include <thread>
#include <vector>

using namespace std::chrono_literals;

static mdp::config base(const std::string& extra)
{
    mdp::config c = mdp::config::from_string("listen=127.0.0.1:0\npeer_heartbeat_delay=10ms\n" + extra);
    c.log.level = spdlog::level::off;
    return c;
}

static unsigned long long repeats(const char* delivered_repeats)
{
    mdp::context a(base(""));
    mdp::context b(base(std::string("delivered_repeats=") + delivered_repeats));
    a.start();
    b.start();
    const auto peer = a.connect(b.local_endpoint());
    const std::string text(100, 'x');
    a.send(peer, std::as_bytes(std::span(text)));
    std::vector<mdp::received_message> in;
    if (b.receive(in, 1, 5s) != 1) {
        std::printf("setup failed: the message was not received\n");
        std::exit(2);
    }
    std::this_thread::sleep_for(3s);
    return b.stats_snapshot().counters.retransmissions_confirmation;
}

int main()
{
    for (const char* n : { "0", "3" }) {
        std::printf("delivered_repeats=%s: confirmation entries sent again: %llu\n", n, repeats(n));
        std::fflush(stdout);
    }
    std::printf("delivered_repeats=4294967294: confirmation entries sent again: %s\n",
                repeats("4294967294") > 3 ? "more than 3" : "3 or fewer");
    std::fflush(stdout);
    std::fflush(stdout);
    std::printf("delivered_repeats=4294967295: confirmation entries sent again: %s\n",
                repeats("4294967295") > 3 ? "more than 3" : "3 or fewer");
}
