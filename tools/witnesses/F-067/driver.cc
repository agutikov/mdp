// F-067 witness driver: one message that the receiving application never takes; does the sender report
// delivery_timeout within 2 s, for a configured delivery_timeout of about 31 and of about 317 years?
#include "mdp/context.h"

#include <chrono>
#include <cstdio>
#include <span>
#include <string>
#include <vector>

using namespace std::chrono_literals;

static bool gives_up(const char* delivery_timeout)
{
    mdp::config c = mdp::config::from_string(std::string("listen=127.0.0.1:0\ndelivery_timeout=") + delivery_timeout);
    c.log.level = spdlog::level::off;
    mdp::context a(c);
    mdp::context b(c);
    a.start();
    b.start();
    const auto peer = a.connect(b.local_endpoint());
    const std::string text(100, 'x');
    a.send(peer, std::as_bytes(std::span(text)));
    std::vector<mdp::event> events;
    const auto end = std::chrono::steady_clock::now() + 2s;
    while (std::chrono::steady_clock::now() < end) {
        a.poll_events(events, 16, 50ms);
    }
    for (const auto& e : events) {
        if (e.type == mdp::event_type::delivery_timeout) {
            return true;
        }
    }
    return false;
}

int main()
{
    for (const char* t : { "1000000000s", "10000000000s" }) {
        std::printf("delivery_timeout=%s: accepted; delivery_timeout event within 2 s: %s\n", t, gives_up(t) ? "yes" : "no");
        std::fflush(stdout);
    }
}
