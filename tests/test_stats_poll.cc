// Two instances send to each other while threads poll their statistics.
// Meant for the thread sanitizer; also checks that counters never go backwards
// between two snapshots and that the output functions work on a running instance.
#include "check.h"

#include "load_generator.h"
#include "mdp/context.h"

#include <atomic>
#include <chrono>
#include <thread>
#include <vector>

using namespace std::chrono_literals;

static mdp::config loopback_config()
{
    mdp::config cfg;
    cfg.listen = mdp::resolve("127.0.0.1", "0");
    return cfg;
}

static void poll_stats(mdp::context& c, std::atomic<bool>& stop, std::atomic<int>& polls)
{
    uint64_t last_tx = 0, last_rx = 0, last_calls = 0;
    while (!stop) {
        auto s = c.stats_snapshot();
        CHECK(s.counters.tx_packets >= last_tx);
        CHECK(s.counters.rx_packets >= last_rx);
        CHECK(s.io.sendmmsg_calls >= last_calls);
        last_tx = s.counters.tx_packets;
        last_rx = s.counters.rx_packets;
        last_calls = s.io.sendmmsg_calls;
        CHECK(s.peer_count == s.peers.size());
        CHECK(!mdp::stats_to_json(s).empty());
        polls++;
    }
}

int main()
{
    constexpr int64_t N = 30000;
    mdp::context rx(loopback_config());
    mdp::config cfg = loopback_config();
    mdp::context tx(cfg);
    rx.start();
    tx.start();
    // The application takes what arrives: with a queue that stays long the confirmations would be held back.
    std::atomic<bool> taken_enough{ false };
    std::thread consumer([&] {
        std::vector<mdp::received_message> in;
        while (!taken_enough) {
            rx.receive(in, 256, 1ms);
            in.clear();
        }
    });
    std::atomic<bool> never{ false };
    CHECK_EQ(generate_load(tx, tx.connect(rx.local_endpoint()), N, 1024, never), N);

    // Data flows one way, confirmations and heartbeats the other: all four
    // library threads are busy while two threads per instance poll.
    std::atomic<bool> stop{ false };
    std::atomic<int> polls{ 0 };
    std::vector<std::thread> pollers;
    for (mdp::context* c : { &tx, &rx, &tx, &rx }) {
        pollers.emplace_back(poll_stats, std::ref(*c), std::ref(stop), std::ref(polls));
    }

    auto end = std::chrono::steady_clock::now() + 20s;
    auto first_sends = [&] {
        auto c = tx.stats_snapshot().counters;
        return c.tx_data_packets - c.retransmissions_data;
    };
    while (first_sends() < static_cast<uint64_t>(N) && std::chrono::steady_clock::now() < end) {
        std::this_thread::sleep_for(10ms);
    }
    std::this_thread::sleep_for(300ms);
    stop = true;
    for (auto& t : pollers) {
        t.join();
    }
    taken_enough = true;
    consumer.join();
    tx.stop();
    rx.stop();

    CHECK_EQ(first_sends(), static_cast<uint64_t>(N)); // retransmissions are extra
    CHECK(rx.stats_snapshot().counters.rx_data_packets > 0);
    CHECK(polls > 10);
    return CHECK_RESULT();
}
