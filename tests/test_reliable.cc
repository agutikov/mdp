// Reliable delivery through the public API, without a packet filter: messages
// sent before the peer exists are retransmitted until it appears; messages to a
// peer that never appears time out and release their state; every message the
// application receives is held to the oracle.
#include "check.h"

#include "mdp/buffer.h"
#include "mdp/context.h"
#include "oracle/oracle.h"

#include <chrono>
#include <set>
#include <thread>

using namespace std::chrono_literals;

static mdp::config fast_config(const char* extra = "")
{
    mdp::config cfg =
        mdp::config::from_string(std::string("packet_retransmission_timeout=20ms\npeer_heartbeat_delay=10ms\n") + extra);
    cfg.listen = mdp::resolve("127.0.0.1", "0");
    return cfg;
}

template<class F>
static bool wait_for(F pred, std::chrono::milliseconds limit = 20s)
{
    auto end = std::chrono::steady_clock::now() + limit;
    while (std::chrono::steady_clock::now() < end) {
        if (pred()) {
            return true;
        }
        std::this_thread::sleep_for(5ms);
    }
    return pred();
}

static void retransmit_until_the_peer_appears()
{
    constexpr int N = 200;
    mdp::context a(fast_config());
    mdp::context b(fast_config()); // bound, not started: nothing reads, nothing confirms
    a.start();
    mdp::peer_id pb = a.connect(b.local_endpoint());

    oracle::reliable_channel orc;
    for (int i = 0; i < N; i++) {
        mdp::buffer p(oracle::pattern_size(i + 1, 300));
        oracle::fill_pattern(i + 1, p.span());
        auto r = a.send(pb, p.cspan());
        CHECK(r.status == mdp::send_status::ok);
        CHECK_EQ(r.id, static_cast<uint64_t>(i + 1));
        orc.sent(0, r.id, p.cspan());
    }
    // nobody confirms: the messages are sent again
    CHECK(wait_for([&] { return a.stats_snapshot().counters.retransmissions_data >= N; }));
    CHECK_EQ(a.stats_snapshot().gauges.pending_transmissions, static_cast<uint64_t>(N));
    CHECK(a.message_state(pb, 1) == mdp::message_status::sent);

    b.start();
    std::vector<mdp::received_message> in;
    std::set<uint64_t> got;
    auto end = std::chrono::steady_clock::now() + 20s;
    while (got.size() < N && std::chrono::steady_clock::now() < end) {
        in.clear();
        b.receive(in, 64, 50ms);
        for (auto& m : in) {
            orc.received(0, m.id, std::span<const std::byte>(m.payload));
            got.insert(m.id);
        }
    }
    CHECK_EQ(got.size(), static_cast<size_t>(N));

    // every message: received and delivered by the peer, exactly once, state released
    CHECK(wait_for([&] { return a.stats_snapshot().counters.messages_confirmed_delivered >= N; }));
    std::vector<mdp::event> ev;
    std::set<uint64_t> rec, del;
    a.poll_events(ev, 100000);
    for (auto& e : ev) {
        if (e.type == mdp::event_type::received_by_peer) {
            CHECK(rec.insert(e.id).second);
        } else if (e.type == mdp::event_type::delivered_by_peer) {
            CHECK(del.insert(e.id).second);
        } else {
            CHECK(false);
        }
    }
    CHECK_EQ(rec.size(), static_cast<size_t>(N));
    CHECK_EQ(del.size(), static_cast<size_t>(N));
    CHECK(a.message_state(pb, 7) == mdp::message_status::delivered_by_peer);
    CHECK(wait_for([&] {
        auto s = a.stats_snapshot();
        auto t = b.stats_snapshot();
        return s.gauges.pending_transmissions == 0 && s.gauges.pending_confirmations == 0 &&
               t.gauges.pending_confirmations == 0 && t.gauges.delivery_queue_length == 0;
    }));
    CHECK_EQ(b.stats_snapshot().counters.messages_delivered, static_cast<uint64_t>(N));
    CHECK(b.stats_snapshot().counters.duplicates_dropped + b.stats_snapshot().counters.stale_dropped > 0);
    CHECK_EQ(a.stats_snapshot().counters.window_anomalies, 0u);
    // the watermark reached the last id at both ends
    CHECK_EQ(a.stats_snapshot().peers[0].ccmid, static_cast<uint64_t>(N));
    CHECK(wait_for([&] { return b.stats_snapshot().peers[0].pccmid == static_cast<uint64_t>(N); }));
    for (auto& p : orc.verify(true)) {
        std::fprintf(stderr, "oracle: %s\n", p.c_str());
        CHECK(false);
    }
}

static void timeout_releases_state()
{
    mdp::context a(fast_config("retransmission_retry_limit=2"));
    mdp::context b(fast_config()); // never started
    a.start();
    mdp::peer_id pb = a.connect(b.local_endpoint());
    mdp::buffer p(10);
    for (int i = 0; i < 5; i++) {
        CHECK(a.send(pb, p.cspan()).status == mdp::send_status::ok);
    }
    CHECK(wait_for([&] { return a.stats_snapshot().counters.messages_timed_out == 5; }));
    // 20 + 40 + 80 ms after the first transmission
    CHECK_EQ(a.stats_snapshot().counters.retransmissions_data, 10u);
    for (uint64_t id = 1; id <= 5; id++) {
        CHECK(a.message_state(pb, id) == mdp::message_status::timed_out);
    }
    auto s = a.stats_snapshot();
    CHECK_EQ(s.gauges.pending_transmissions, 0u);
    CHECK_EQ(s.peers[0].ccmid, 5u); // abandoned messages do not hold the watermark back
    std::vector<mdp::event> ev;
    a.poll_events(ev, 100);
    CHECK_EQ(ev.size(), 5u);
    for (auto& e : ev) {
        CHECK(e.type == mdp::event_type::timeout);
    }
    // the limit counts unconfirmed messages: it is free again
    CHECK(a.send(pb, p.cspan()).status == mdp::send_status::ok);
}

static void queue_limits()
{
    mdp::config cfg = fast_config("max_enqueued_messages=4\nmax_enqueued_packets=2\n");
    mdp::context a(cfg);
    mdp::context b(fast_config()); // never started
    a.start();
    mdp::peer_id pb = a.connect(b.local_endpoint());
    mdp::buffer p(10);
    int ok = 0;
    for (int i = 0; i < 10; i++) {
        ok += a.send(pb, p.cspan()).status == mdp::send_status::ok;
    }
    CHECK_EQ(ok, 4);
    CHECK(wait_for([&] { return a.stats_snapshot().counters.messages_sent >= 2; }));
    std::this_thread::sleep_for(100ms);
    // two messages are on the wire, the span limit keeps the other two queued
    CHECK_EQ(a.stats_snapshot().gauges.pending_transmissions, 2u);
    CHECK(a.message_state(pb, 3) == mdp::message_status::queued);
    CHECK(a.send(pb, p.cspan()).status == mdp::send_status::queue_full);
}

int main()
{
    retransmit_until_the_peer_appears();
    timeout_releases_state();
    queue_limits();
    return CHECK_RESULT();
}
