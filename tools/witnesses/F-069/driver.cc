// F-069 witness driver: one message at a time between two instances, a retransmission timeout (3 ms) near the round
// trip (the other side holds what it sends for 1 to 3 ms), and threads that keep the sender's record of the peer busy
// by asking for the states of its messages. The length of every episode of one message is read from the sender's
// statistics (recovery.recovery_time), whose episodes begin with a retransmission after a whole timeout.
#include "mdp/context.h"
#include "mdp/filter.h"

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <span>
#include <string>
#include <thread>
#include <vector>

using namespace std::chrono_literals;

static mdp::config base()
{
    mdp::config c = mdp::config::from_string("listen=127.0.0.1:0\npacket_retransmission_timeout=3ms\nrecovery_histograms=true");
    c.log.level = spdlog::level::off;
    return c;
}

int main()
{
    // The other side holds what it sends for a while that varies around the sender's timeout.
    mdp::config rc = base();
    std::atomic<uint64_t> n{ 0 };
    rc.filter = [&n](mdp::filter_direction d, const mdp::endpoint&, std::span<const std::byte>) {
        mdp::filter_verdict v;
        if (d == mdp::filter_direction::tx) {
            v.delay = std::chrono::microseconds(1000 + (n++ * 397) % 2000);
        }
        return v;
    };
    mdp::context a(base());
    mdp::context b(rc);
    a.start();
    b.start();
    const auto peer = a.connect(b.local_endpoint());
    std::atomic<bool> stop{ false };
    std::vector<std::thread> askers;
    for (int i = 0; i < 4; i++) {
        askers.emplace_back([&] {
            while (!stop) {
                (void)a.message_states(peer); // every tracked message: the record is held for a while
                std::this_thread::sleep_for(100us);
            }
        });
    }
    const std::string text(100, 'x');
    for (int i = 0; i < 20000; i++) {
        a.send(peer, std::as_bytes(std::span(text)));
    }
    std::vector<mdp::received_message> first;
    for (int i = 0; i < 300; i++) {
        first.clear();
        b.receive(first, 100000, 10ms);
    }
    const auto rto = 3'000'000ULL;
    uint64_t count = 0, sum = 0, sent = 0, episodes = 0, short_ones = 0, shortest = ~0ULL;
    const auto end = std::chrono::steady_clock::now() + 20s;
    std::vector<mdp::received_message> in;
    std::vector<mdp::event> ev;
    while (std::chrono::steady_clock::now() < end && short_ones == 0) {
        const auto sm = a.send(peer, std::as_bytes(std::span(text)));
        if (sm.status != mdp::send_status::ok) {
            std::this_thread::sleep_for(1ms);
            continue;
        }
        sent++;
        const mdp::msg_id ids[1] = { sm.id };
        for (int i = 0; i < 20000; i++) {
            in.clear();
            b.receive(in, 16, 0ms);
            const auto s = a.message_states(peer, ids);
            if (s[0] != mdp::message_status::queued && s[0] != mdp::message_status::sent) {
                break;
            }
            std::this_thread::sleep_for(50us);
        }
        const auto st = a.stats_snapshot();
        const auto& r = st.recovery.recovery_time;
        if (r.count == count + 1) {
            const uint64_t took = r.sum_ns - sum;
            episodes++;
            shortest = took < shortest ? took : shortest;
            if (took < rto) {
                short_ones++;
            }
        }
        count = r.count;
        sum = r.sum_ns;
    }
    stop = true;
    for (auto& t : askers) {
        t.join();
    }
    std::fprintf(stderr,
                 "messages %llu, episodes of one message %llu, shortest %llu ns\n",
                 (unsigned long long)sent,
                 (unsigned long long)episodes,
                 (unsigned long long)shortest);
    std::printf("a recovery episode shorter than the retransmission timeout it began with: %s\n",
                short_ones != 0 ? "recorded" : "none in 20 s");
    std::fflush(stdout);
    std::_Exit(0);
}
