// Two contexts in one process exchange packets over loopback.
//
// Every message sent reaches the other instance exactly once (the datagrams
// the sender repeats are counted as duplicates), and each side learns the other
// as a peer.
#include "check.h"

#include "load_generator.h"
#include "mdp/context.h"

#include <atomic>
#include <chrono>
#include <thread>

using namespace std::chrono_literals;

static mdp::config loopback_config()
{
    mdp::config cfg;
    cfg.listen = mdp::resolve("127.0.0.1", "0");
    return cfg;
}

template<class F>
static bool wait_for(F pred, std::chrono::milliseconds limit = 10s)
{
    auto end = std::chrono::steady_clock::now() + limit;
    while (std::chrono::steady_clock::now() < end) {
        if (pred()) {
            return true;
        }
        std::this_thread::sleep_for(10ms);
    }
    return pred();
}

int main()
{
    constexpr int64_t N = 2000;

    // Two idle instances in the same process, started, no traffic.
    mdp::context a(loopback_config());
    mdp::context b(loopback_config());
    a.start();
    b.start();

    CHECK(a.local_endpoint().port() != 0);
    CHECK(b.local_endpoint().port() != 0);
    CHECK(a.local_endpoint().port() != b.local_endpoint().port());

    // Same-process second instance on a taken port is refused, not shared.
    {
        mdp::config clash;
        clash.listen = a.local_endpoint();
        bool threw = false;
        try {
            mdp::context c(clash);
        } catch (const std::exception&) {
            threw = true;
        }
        CHECK(threw);
    }

    mdp::config acfg = loopback_config();
    mdp::config bcfg = loopback_config();
    // The active pair: tx generates N data messages towards rx.
    mdp::context rx(bcfg);
    mdp::context tx(acfg);

    rx.start();
    tx.start();
    std::atomic<bool> never{ false };
    CHECK_EQ(generate_load(tx, tx.connect(rx.local_endpoint()), N, 1024, never), N);

    CHECK(wait_for([&] { return tx.stats_snapshot().counters.tx_packets >= static_cast<uint64_t>(N); }));
    auto distinct = [](const mdp::counters& c) { return c.rx_data_packets - c.duplicates_dropped; };
    CHECK(wait_for([&] { return distinct(rx.stats_snapshot().counters) == static_cast<uint64_t>(N); }));
    // Let in-flight datagrams land.
    std::this_thread::sleep_for(500ms);

    auto s = tx.stats_snapshot().counters;
    auto r = rx.stats_snapshot().counters;
    CHECK_EQ(distinct(r), static_cast<uint64_t>(N));
    CHECK(r.rx_data_packets >= static_cast<uint64_t>(N));
    CHECK(r.rx_data_bytes == r.rx_data_packets * 1044);
    CHECK(r.rx_packets >= r.rx_data_packets);
    CHECK(s.tx_packets >= static_cast<uint64_t>(N));

    // The receiver learned the sender as a peer; the sender learned the
    // receiver from its service packets (heartbeats/confirmations).
    CHECK(rx.peer_count() == 1);
    CHECK(wait_for([&] { return tx.peer_count() == 1; }));
    CHECK(!tx.failed());
    CHECK(!rx.failed());

    // The idle pair is untouched by the traffic.
    CHECK(a.stats_snapshot().counters.rx_packets == 0);
    CHECK(a.peer_count() == 0);
    CHECK(b.peer_count() == 0);

    tx.stop();
    rx.stop();

    // Counters stop moving after stop().
    auto s1 = tx.stats_snapshot().counters;
    std::this_thread::sleep_for(100ms);
    CHECK(tx.stats_snapshot().counters.tx_packets == s1.tx_packets);

    return CHECK_RESULT();
}
