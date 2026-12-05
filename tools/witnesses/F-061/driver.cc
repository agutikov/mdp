// F-061 witness driver: an instance whose config::on_error asks for the statistics of its own context. The failure is
// the one the library raises itself while it holds a peer's mutex: more unacknowledged confirmations than
// config::max_pending_confirmations (1 here, 50 messages from the other instance).
#include "mdp/context.h"

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <span>
#include <string>
#include <thread>

using namespace std::chrono_literals;

static mdp::config base()
{
    mdp::config c = mdp::config::from_string("listen=127.0.0.1:0");
    c.log.level = spdlog::level::off;
    return c;
}

int main()
{
    std::atomic<int> entered{ 0 }, returned{ 0 };
    mdp::context* victim = nullptr;
    mdp::config rc = base();
    rc.max_pending_confirmations = 1;
    rc.on_error = [&](const mdp::error& e) {
        std::printf("on_error: entered (%s)\n",
                    e.code == mdp::error_code::confirmations_overflow ? "confirmations_overflow" : "another error");
        std::fflush(stdout);
        entered = 1;
        victim->stats_snapshot(); // "every member function may be called from any thread at any time"
        returned = 1;
    };
    // Never destroyed: a deadlocked receiver thread cannot be joined.
    auto* b = new mdp::context(rc);
    victim = b;
    mdp::context a(base());
    a.start();
    b->start();
    const auto peer = a.connect(b->local_endpoint());
    const std::string text(100, 'x');
    for (int i = 0; i < 50; i++) {
        a.send(peer, std::as_bytes(std::span(text)));
    }
    for (int i = 0; i < 500 && !returned; i++) {
        std::this_thread::sleep_for(10ms);
    }
    if (!entered) {
        std::printf("on_error: never called\n");
    } else if (returned) {
        std::printf("on_error: stats_snapshot() inside it returned\n");
    } else {
        std::printf("on_error: stats_snapshot() inside it did not return within 5 s\n");
    }
    std::fflush(stdout);
    std::_Exit(returned ? 0 : 1);
}
