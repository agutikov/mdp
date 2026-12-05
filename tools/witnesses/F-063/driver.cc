// F-063 witness driver: blacklist() of an IPv6 address, which connect() refuses ("only IPv4 is supported").
#include "mdp/context.h"

#include <chrono>
#include <cstdio>
#include <exception>
#include <thread>

using namespace std::chrono_literals;

int main()
{
    const mdp::endpoint v6 = mdp::resolve("::1", "9");
    for (const bool blocked : { true, false }) {
        mdp::config c = mdp::config::from_string("listen=127.0.0.1:0");
        c.log.level = spdlog::level::off;
        mdp::context a(c);
        a.start();
        try {
            a.blacklist(v6, blocked);
            std::printf("blacklist([::1]:9, %s): accepted, peers %zu\n", blocked ? "true" : "false", a.peer_count());
        } catch (const std::exception& e) {
            std::printf("blacklist([::1]:9, %s): threw: %s\n", blocked ? "true" : "false", e.what());
            continue;
        }
        for (int i = 0; i < 300 && !a.failed(); i++) {
            std::this_thread::sleep_for(10ms);
        }
        const auto err = a.last_error();
        std::printf("  within 3 s: failed() %s%s%s%s\n",
                    a.failed() ? "true" : "false",
                    err ? " (" : "",
                    err ? err->message.c_str() : "",
                    err ? ")" : "");
    }
}
