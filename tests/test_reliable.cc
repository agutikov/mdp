// Reliable delivery through the public API, without loss: messages wait until the
// peer has answered; messages a live peer does not confirm are retransmitted until it
// does or they time out and release their state; messages to a peer that never
// answers wait and time out at the same time; every message the application
// receives is held to the oracle. (A filter only mutes the data a receiver gets.)
#include "check.h"

#include "mdp/buffer.h"
#include "mdp/context.h"
#include "oracle/oracle.h"

#include <atomic>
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

// A filter that drops the data datagrams a receiver gets while `mute` is set (it still
// answers with confirmations): a peer that is alive but confirms nothing.
static mdp::config fast_config_muted(std::atomic<bool>& mute, const char* extra = "")
{
    mdp::config cfg = fast_config(extra);
    cfg.filter = [&mute](mdp::filter_direction dir, const mdp::endpoint&, std::span<const std::byte> datagram) {
        mdp::filter_verdict v;
        v.drop = dir == mdp::filter_direction::rx && mute.load() && !datagram.empty() &&
                 (static_cast<uint8_t>(datagram[0]) & 0x80) == 0;
        return v;
    };
    return cfg;
}

// Nothing is sent to a peer before it has answered; what waits is delivered once it does.
static void messages_wait_for_the_peer()
{
    constexpr int N = 200;
    // A retransmission timeout long against any confirmation delay (sanitizer builds
    // included), so that "nothing retransmitted" below does not depend on speed; data sent
    // before the peer answered is caught by tx_data_packets staying 0.
    mdp::config ca = fast_config();
    ca.packet_retransmission_timeout = std::chrono::seconds(2);
    mdp::context a(ca);
    mdp::context b(fast_config()); // bound, not started: nothing reads, nothing answers
    a.start();
    mdp::peer_id pb = a.connect(b.local_endpoint());
    mdp::buffer p(300);
    for (int i = 0; i < N; i++) {
        CHECK(a.send(pb, p.cspan()).status == mdp::send_status::ok);
    }
    // the hello (a heartbeat with our incarnation) is repeated, data is not sent
    CHECK(wait_for([&] { return a.stats_snapshot().counters.tx_heartbeat_packets >= 5; }));
    CHECK_EQ(a.stats_snapshot().counters.tx_data_packets, 0u);
    CHECK_EQ(a.stats_snapshot().gauges.pending_transmissions, 0u);
    CHECK(a.message_state(pb, 1) == mdp::message_status::queued);

    b.start();
    std::vector<mdp::received_message> in;
    size_t got = 0;
    auto end = std::chrono::steady_clock::now() + 20s;
    while (got < N && std::chrono::steady_clock::now() < end) {
        in.clear();
        b.receive(in, 64, 50ms);
        got += in.size();
    }
    CHECK_EQ(got, static_cast<size_t>(N));
    CHECK(wait_for([&] { return a.stats_snapshot().counters.messages_confirmed_delivered >= N; }));
    CHECK_EQ(a.stats_snapshot().counters.retransmissions_data, 0u);
}

static void retransmit_until_the_peer_confirms()
{
    constexpr int N = 200;
    std::atomic<bool> mute{ true };
    mdp::context a(fast_config());
    mdp::context b(fast_config_muted(mute)); // alive, but drops the data it gets
    a.start();
    b.start();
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

    mute = false;
    std::vector<mdp::received_message> in;
    std::set<uint64_t> got;
    auto end = std::chrono::steady_clock::now() + 20s;
    while (got.size() < N && std::chrono::steady_clock::now() < end) {
        in.clear();
        b.receive(in, 64, 50ms);
        for (auto& m : in) {
            orc.received(0, m.id, m.payload.cspan());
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
    CHECK_EQ(a.stats_snapshot().counters.window_anomalies, 0u);
    // the watermark reached the last id at both ends
    CHECK_EQ(a.stats_snapshot().peers[0].ccmid, static_cast<uint64_t>(N));
    CHECK(wait_for([&] { return b.stats_snapshot().peers[0].pccmid == static_cast<uint64_t>(N); }));
    for (auto& p : orc.verify(true)) {
        std::fprintf(stderr, "oracle: %s\n", p.c_str());
        CHECK(false);
    }
}

// A peer that never answers: the messages wait and then end like sent ones that were never confirmed,
// at the same time, without having been sent.
static void timeout_of_messages_to_a_silent_peer()
{
    mdp::context a(fast_config("retransmission_retry_limit=2"));
    mdp::context b(fast_config()); // never started
    a.start();
    mdp::peer_id pb = a.connect(b.local_endpoint());
    mdp::buffer p(10);
    for (int i = 0; i < 5; i++) {
        CHECK(a.send(pb, p.cspan()).status == mdp::send_status::ok);
    }
    CHECK(a.message_state(pb, 1) == mdp::message_status::queued);
    CHECK(wait_for([&] { return a.stats_snapshot().counters.messages_timed_out == 5; })); // 20 + 40 + 80 ms
    CHECK_EQ(a.stats_snapshot().counters.tx_data_packets, 0u);
    for (uint64_t id = 1; id <= 5; id++) {
        CHECK(a.message_state(pb, id) == mdp::message_status::timed_out);
    }
    CHECK_EQ(a.stats_snapshot().peers[0].ccmid, 5u);
    std::vector<mdp::event> ev;
    a.poll_events(ev, 100);
    CHECK_EQ(ev.size(), 5u);
    CHECK(a.send(pb, p.cspan()).status == mdp::send_status::ok); // the limit is free again
}

static void timeout_releases_state()
{
    std::atomic<bool> mute{ true };
    mdp::context a(fast_config("retransmission_retry_limit=2"));
    mdp::context b(fast_config_muted(mute)); // alive, confirms nothing
    a.start();
    b.start();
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
    std::atomic<bool> mute{ true };
    mdp::config cfg = fast_config("max_enqueued_messages=4\nmax_enqueued_packets=2\n");
    mdp::context a(cfg);
    mdp::context b(fast_config_muted(mute)); // alive, confirms nothing
    a.start();
    b.start();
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

// A silent, unpinned peer with nothing held for it is evicted, once, with the
// callback; a pinned peer is not.
static void idle_peers_are_evicted()
{
    std::atomic<int> evicted{ 0 };
    mdp::config cb = fast_config("peer_heartbeat_timeout=300ms\n");
    cb.on_peer_evicted = [&](mdp::peer_id, const mdp::endpoint&) { evicted++; };
    mdp::context b(cb);
    mdp::context pinned(fast_config("peer_heartbeat_timeout=300ms\n"));
    b.start();
    pinned.start();
    {
        mdp::context a(fast_config());
        a.start();
        mdp::peer_id pb = a.connect(b.local_endpoint());
        mdp::buffer p(10);
        CHECK(a.send(pb, p.cspan()).status == mdp::send_status::ok);
        std::vector<mdp::received_message> in;
        CHECK(wait_for([&] {
            b.receive(in, 1, 50ms);
            return !in.empty();
        }));
        // b learns the watermark and the delivered confirmation is sent; then a goes away
        CHECK(wait_for([&] { return a.stats_snapshot().counters.messages_confirmed_delivered == 1; }));
        std::this_thread::sleep_for(100ms);
        a.stop();
    }
    CHECK_EQ(b.peer_count(), 1u);
    CHECK(wait_for([&] { return b.peer_count() == 0; }));
    CHECK_EQ(evicted.load(), 1);
    CHECK_EQ(b.stats_snapshot().counters.peers_evicted, 1u);

    // pinned: kept
    pinned.connect(b.local_endpoint());
    std::this_thread::sleep_for(700ms);
    CHECK_EQ(pinned.peer_count(), 1u);
}

// stop(timeout) lets accepted messages be confirmed first and refuses new ones.
static void stop_drains()
{
    mdp::context a(fast_config());
    mdp::context b(fast_config());
    a.start();
    b.start();
    mdp::peer_id pb = a.connect(b.local_endpoint());
    mdp::buffer p(100);
    for (int i = 0; i < 200; i++) {
        CHECK(a.send(pb, p.cspan()).status == mdp::send_status::ok);
    }
    std::atomic<bool> drained{ false };
    std::thread t([&] { drained = a.stop(20s); });
    // From the moment stop() runs on its thread new messages are refused. The thread starts when the system lets it:
    // send until one is refused; those sent before are accepted, so they are drained and delivered like the first 200.
    uint64_t accepted = 200;
    mdp::send_status last = mdp::send_status::ok;
    for (int i = 0; i < 100000 && last == mdp::send_status::ok; i++) {
        last = a.send(pb, p.cspan()).status;
        if (last == mdp::send_status::ok) {
            accepted++;
            std::this_thread::yield();
        }
    }
    CHECK(last == mdp::send_status::stopped);
    t.join();
    CHECK(drained);
    CHECK_EQ(b.stats_snapshot().counters.messages_delivered + b.stats_snapshot().gauges.delivery_queue_length, accepted);
    // without a drain, stop() is immediate
    mdp::context c(fast_config());
    c.start();
    c.send(c.connect(b.local_endpoint()), p.cspan());
    c.stop();
}

int main()
{
    idle_peers_are_evicted();
    stop_drains();
    messages_wait_for_the_peer();
    retransmit_until_the_peer_confirms();
    timeout_of_messages_to_a_silent_peer();
    timeout_releases_state();
    queue_limits();
    return CHECK_RESULT();
}
