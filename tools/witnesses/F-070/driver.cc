// F-070 witness driver: the sequence of the test `reliable` (`idle_peers_are_evicted`): an instance sends one message and
// stops, and the other side evicts it as idle. The eviction is announced in the log between the removal of the peer and
// the call of on_peer_evicted; a log sink that holds that one line stands for a sender thread that is slow there.
#include "mdp/buffer.h"
#include "mdp/context.h"

#include <spdlog/sinks/callback_sink.h>

#include <atomic>
#include <chrono>
#include <cstdio>
#include <memory>
#include <string_view>
#include <thread>
#include <vector>

using namespace std::chrono_literals;

static mdp::config base(const char* extra = "")
{
    mdp::config c = mdp::config::from_string(
        std::string("listen=127.0.0.1:0\npacket_retransmission_timeout=20ms\npeer_heartbeat_delay=10ms\n") + extra);
    c.log.level = spdlog::level::off;
    return c;
}

template<class F>
static bool wait_for(F pred)
{
    const auto end = std::chrono::steady_clock::now() + 20s;
    while (std::chrono::steady_clock::now() < end) {
        if (pred()) {
            return true;
        }
        std::this_thread::sleep_for(5ms);
    }
    return pred();
}

int main()
{
    std::atomic<int> evicted{ 0 };
    mdp::config cb = base("peer_heartbeat_timeout=300ms\n");
    cb.on_peer_evicted = [&](mdp::peer_id, const mdp::endpoint&) { evicted++; };
    auto sink = std::make_shared<spdlog::sinks::callback_sink_mt>([](const spdlog::details::log_msg& m) {
        if (std::string_view(m.payload.data(), m.payload.size()).find("evicted") != std::string_view::npos) {
            std::this_thread::sleep_for(500ms);
        }
    });
    cb.log.level = spdlog::level::info;
    cb.log.logger = std::make_shared<spdlog::logger>("f070", sink);
    mdp::context b(cb);
    b.start();
    {
        mdp::context a(base());
        a.start();
        const mdp::peer_id pb = a.connect(b.local_endpoint());
        const mdp::buffer p(10);
        if (a.send(pb, p.cspan()).status != mdp::send_status::ok) {
            std::puts("send refused");
            return 1;
        }
        std::vector<mdp::received_message> in;
        if (!wait_for([&] {
                b.receive(in, 1, 50ms);
                return !in.empty();
            }) ||
            !wait_for([&] { return a.stats_snapshot().counters.messages_confirmed_delivered == 1; })) {
            std::puts("the message was not delivered and confirmed");
            return 1;
        }
        std::this_thread::sleep_for(100ms);
        a.stop();
    }
    if (!wait_for([&] { return b.peer_count() == 0; })) {
        std::puts("the peer was not evicted");
        return 1;
    }
    const int at_once = evicted.load();
    const bool later = wait_for([&] { return evicted.load() == 1; });
    std::printf("on_peer_evicted calls when peer_count() is 0: %d; later: %s\n", at_once, later ? "1" : "not 1");
    return 0;
}
