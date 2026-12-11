// The stop sequence: stopping loses nothing that was confirmed.
//
//   1. a packet-level script against a raw peer (the packets and the states they produce are computed
//      in the comments): new ids and new peers are refused, blocks of a message already begun are
//      taken, the closing notice names the refused ids, and the network is closed only when the peer's
//      watermark has passed everything that was confirmed or refused;
//   2. a confirmation lost on the way is sent again before the socket closes (the linger);
//   3. a sender ends its queued and the named messages as refused (known not delivered);
//   4. an application that never calls receive(): the stop ends at its budget, the dropped count is
//      reported, nothing hangs;
//   5. invariance: a request/response run stopped mid-flight with packets dropped, duplicated and
//      reordered, for several seeds and stop moments: what the sender saw confirmed is what the
//      application got. A stop moment is a count of datagrams the closing instance has seen, never a
//      time, and every wait ends on a condition (the limits are only there so that a failure ends);
//   6. a context with nothing outstanding: stop() returns only when a closing notice to every peer has left it.
#include "check.h"

#include "mdp/context.h"
#include "mdp/filter.h"
#include "raw_packets.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <map>
#include <mutex>
#include <poll.h>
#include <set>
#include <thread>
#include <vector>

using namespace std::chrono_literals;

static mdp::config fast_config(size_t block = 1024)
{
    mdp::config cfg = mdp::config::from_string("packet_retransmission_timeout=20ms\n"
                                               "peer_heartbeat_delay=10ms\n"
                                               "retransmission_retry_limit=30\n"
                                               "block_size=" +
                                               std::to_string(block) + "\n");
    cfg.listen = mdp::resolve("127.0.0.1", "0");
    return cfg;
}

template<class F>
static bool wait_for(F pred, std::chrono::milliseconds limit = 30s)
{
    auto end = std::chrono::steady_clock::now() + limit;
    while (std::chrono::steady_clock::now() < end) {
        if (pred()) {
            return true;
        }
        std::this_thread::sleep_for(2ms);
    }
    return pred();
}

// ---- a raw peer ---------------------------------------------------------------------------------

// What a datagram sent to the raw peer says.
struct seen
{
    mdp::wire::parsed p;
    mdp::buffer bytes;
};

// Reads every datagram that arrived at `r` and, when `until` says so, keeps reading (up to a limit that only ends a
// failure) until one satisfies it. The datagrams are appended to `all`.
template<class F>
static bool read_until(raw::socket_to& r, std::vector<seen>& all, F until, std::chrono::milliseconds limit = 30s)
{
    const auto end = std::chrono::steady_clock::now() + limit;
    size_t tested = 0;
    for (;;) {
        for (; tested < all.size(); tested++) {
            if (until(all[tested])) {
                return true;
            }
        }
        if (std::chrono::steady_clock::now() >= end) {
            return false;
        }
        pollfd pfd{ r.fd, POLLIN, 0 };
        if (::poll(&pfd, 1, 20) > 0) {
            mdp::buffer b(2048);
            ssize_t n = ::recv(r.fd, b.data(), b.size(), 0);
            if (n > 0) {
                seen s;
                s.bytes = mdp::buffer(b.cspan().first(static_cast<size_t>(n)));
                s.p = mdp::wire::parse(s.bytes.cspan(), false, false, 1024);
                all.push_back(std::move(s));
            }
        }
    }
}

static bool names_refused(const seen& s, uint64_t id)
{
    if (s.p.cls != mdp::wire::pkt_class::closing) {
        return false;
    }
    bool found = false;
    s.p.for_each_refused([&](uint64_t x) { found = found || x == id; });
    return found;
}

static bool confirms(const seen& s, uint64_t id)
{
    if (s.p.cls != mdp::wire::pkt_class::confirmation) {
        return false;
    }
    bool found = false;
    s.p.for_each_entry(
        [](uint64_t) { return uint64_t{ 0 }; },
        [&](const mdp::wire::entry_view& e) { found = found || (e.type == mdp::wire::entry_received && e.id == id); });
    return found;
}

// ---- 1. the scripted sequence ---------------------------------------------------------------------

// The raw peer R (incarnation `raw::peer_incarnation`) sends to the instance A:
//
//   before the stop     R: hello (confirmation, watermark 0)      A answers R's incarnation
//                       R: data id 1 (100 bytes)                  A: confirmed {1}, queue {1}
//                       R: block 0 of message 4 (1500 bytes)      A: incomplete {4}
//   A: stop(30 s, 30 s) A closing: notice N1 (no ids) and heartbeat; A is not quiet: confirmed {1}, incomplete {4}
//   while closing       R: data id 2                              refused {2}, not confirmed; notice names 2
//                       R: block 0 of message 3 (1500 bytes)      refused {2,3}; notice names 2 and 3
//                       R: data id 1 again                        a duplicate of a confirmed id: answered, not refused
//                       R: block 1 of message 4                   message 4 completes: confirmed {1,4}, queue {1,4}
//   the watermark       R: heartbeat, watermark 4                 confirmed {}, refused {}: quiet, socket closed
//   computed answers    A's application gets {1, 4} and never 2 or 3; messages_refused_closing = 2;
//                       duplicates_dropped = 1; messages_dropped_at_stop = 0; stop() returns true;
//                       R never saw a confirmation entry for 2 or 3 and saw a notice naming each.
static void scripted_sequence()
{
    mdp::context a(fast_config());
    a.start();
    raw::socket_to r(a.local_endpoint());
    std::vector<seen> got;

    r.send(raw::confirmation(0, {}, 0).cspan());
    CHECK(wait_for([&] { return a.peer_count() == 1; }));
    r.send(raw::datagram(0, 1, raw::filled(100, 0xA1).cspan()).cspan());
    const auto block0 = raw::filled(1024, 0xB4);
    const auto block1 = raw::filled(476, 0xB5);
    r.send(raw::block_datagram(4, 1500, 0, block0.cspan()).cspan());
    CHECK(wait_for([&] {
        auto s = a.stats_snapshot();
        return s.counters.messages_received == 2 && s.gauges.incomplete_messages == 1;
    }));

    std::atomic<bool> stop_result{ false }, stop_done{ false };
    std::thread stopper([&] {
        stop_result = a.stop(30s, 30s);
        stop_done = true;
    });
    // the first notice names nothing
    CHECK(read_until(r, got, [&](const seen& s) { return s.p.cls == mdp::wire::pkt_class::closing; }));
    for (const seen& s : got) {
        if (s.p.cls == mdp::wire::pkt_class::closing) {
            CHECK_EQ(s.p.closing_incarnation(), a.incarnation());
            CHECK_EQ(s.p.answers(), raw::peer_incarnation);
            CHECK_EQ(s.p.payload.size(), 8u);
            break;
        }
    }
    CHECK(!stop_done);

    r.send(raw::datagram(0, 2, raw::filled(100, 0xA2).cspan()).cspan());
    r.send(raw::block_datagram(3, 1500, 0, block0.cspan()).cspan());
    CHECK(wait_for([&] { return a.stats_snapshot().counters.messages_refused_closing == 2; }));
    CHECK(read_until(r, got, [&](const seen& s) { return names_refused(s, 2); }));
    CHECK(read_until(r, got, [&](const seen& s) { return names_refused(s, 3); }));

    r.send(raw::datagram(0, 1, raw::filled(100, 0xA1).cspan()).cspan());
    CHECK(wait_for([&] { return a.stats_snapshot().counters.duplicates_dropped == 1; }));
    r.send(raw::block_datagram(4, 1500, 1, block1.cspan()).cspan());
    CHECK(read_until(r, got, [&](const seen& s) { return confirms(s, 4); }));
    CHECK(read_until(r, got, [&](const seen& s) { return confirms(s, 1); }));
    CHECK(!stop_done); // R's watermark is still 0: the confirmations are not known to have arrived

    // R's watermark passes everything
    r.send(raw::confirmation(4, {}, a.incarnation()).cspan());
    std::vector<mdp::received_message> out;
    CHECK(wait_for([&] {
        a.receive(out, 16, 20ms);
        return out.size() >= 2;
    }));
    stopper.join();
    CHECK(stop_result);

    std::set<mdp::msg_id> ids;
    for (const auto& m : out) {
        ids.insert(m.id);
    }
    CHECK(ids == (std::set<mdp::msg_id>{ 1, 4 }));
    CHECK_EQ(out.size(), 2u);
    // what A sent to R is all in R's socket now: read the rest
    read_until(r, got, [](const seen&) { return false; }, 100ms);
    for (const seen& s : got) {
        CHECK(!confirms(s, 2));
        CHECK(!confirms(s, 3));
    }
    auto st = a.stats_snapshot();
    CHECK_EQ(st.counters.messages_refused_closing, 2u);
    CHECK_EQ(st.counters.duplicates_dropped, 1u);
    CHECK_EQ(st.counters.messages_dropped_at_stop, 0u);
    CHECK_EQ(st.counters.peers_refused_closing, 0u);
    CHECK(st.counters.tx_closing_packets >= 1);
    CHECK_EQ(st.counters.tx_packets,
             st.counters.tx_data_packets + st.counters.tx_confirmation_packets + st.counters.tx_heartbeat_packets +
                 st.counters.tx_closing_packets);
    CHECK_EQ(st.gauges.delivery_queue_length, 0u);
}

// A peer that appears while the instance is closing gets no record, no reply and no confirmation.
static void new_peer_while_closing()
{
    mdp::context a(fast_config());
    a.start();
    raw::socket_to known(a.local_endpoint());
    known.send(raw::confirmation(0, {}, 0).cspan());
    known.send(raw::datagram(0, 1, raw::filled(100, 0xA1).cspan()).cspan());
    CHECK(wait_for([&] { return a.peer_count() == 1 && a.stats_snapshot().counters.messages_received == 1; }));

    std::thread stopper([&] { a.stop(30s, 30s); });
    CHECK(wait_for([&] { return a.stats_snapshot().counters.tx_closing_packets >= 1; }));

    raw::socket_to stranger(a.local_endpoint());
    stranger.send(raw::confirmation(0, {}, 0).cspan());
    stranger.send(raw::datagram(0, 1, raw::filled(100, 0xC1).cspan()).cspan());
    stranger.send(raw::datagram(0x82, raw::peer_incarnation, raw::words({ raw::peer_incarnation }).cspan()).cspan());
    CHECK(wait_for([&] { return a.stats_snapshot().counters.peers_refused_closing >= 2; }));
    CHECK_EQ(a.peer_count(), 1u);
    CHECK_EQ(a.peers().size(), 1u);
    CHECK_EQ(a.stats_snapshot().counters.messages_refused_closing, 0u);
    {
        pollfd pfd{ stranger.fd, POLLIN, 0 };
        CHECK_EQ(::poll(&pfd, 1, 100), 0); // nothing came back
    }
    CHECK_EQ(a.stats_snapshot().counters.rx_closing_packets, 1u); // the notice of a stranger is read, and does nothing
    CHECK_EQ(a.peer_count(), 1u);

    // the known peer lets go: R's watermark passes id 1
    known.send(raw::confirmation(1, {}, a.incarnation()).cspan());
    std::vector<mdp::received_message> out;
    CHECK(wait_for([&] {
        a.receive(out, 16, 20ms);
        return out.size() >= 1;
    }));
    stopper.join();
    CHECK_EQ(a.peer_count(), 1u);
}

// ---- 2. the linger --------------------------------------------------------------------------------

// A takes B's message and sends its confirmation, which the filter drops. A is told to stop: the socket must stay
// open until B has the confirmation (B sends the message again, A answers the duplicate), so that B sees it
// received and A's application gets it. Without the linger B would send into a closed socket until it gave the
// message up.
static void linger_for_the_last_confirmation()
{
    std::atomic<bool> dropped{ false };
    mdp::config acfg = fast_config();
    acfg.filter = [&](mdp::filter_direction dir, const mdp::endpoint&, std::span<const std::byte> d) {
        mdp::filter_verdict v;
        // the first confirmation that carries an entry (more than the two words)
        if (dir == mdp::filter_direction::tx && d.size() > mdp::wire::header_size + 16 &&
            (static_cast<uint8_t>(d[0]) & 0x81) == 0x81 && !dropped.exchange(true)) {
            v.drop = true;
        }
        return v;
    };
    mdp::context a(acfg);
    mdp::context b(fast_config());
    a.start();
    b.start();
    mdp::peer_id pa = b.connect(a.local_endpoint());
    mdp::buffer payload(100);
    auto sent = b.send(pa, payload.cspan());
    CHECK(sent.status == mdp::send_status::ok);
    CHECK(wait_for([&] { return dropped.load(); }));

    // A's application does not take the message before B has the confirmation: the message is confirmed
    // whether or not the application has taken it.
    std::atomic<bool> result{ false };
    std::thread stopper([&] { result = a.stop(30s, 30s); });
    std::vector<mdp::event> ev;
    bool received = false;
    CHECK(wait_for([&] {
        b.poll_events(ev, 16);
        for (const auto& e : ev) {
            CHECK(e.type != mdp::event_type::timeout);
            received = received || (e.type == mdp::event_type::delivered && e.id == sent.id);
        }
        ev.clear();
        return received;
    }));
    std::vector<mdp::received_message> out;
    CHECK(wait_for([&] {
        a.receive(out, 16, 20ms);
        return out.size() >= 1;
    }));
    stopper.join();
    CHECK(result);
    CHECK_EQ(out.size(), 1u);
    // A sent the confirmation again by itself, while it waited for B's watermark
    CHECK(a.stats_snapshot().counters.retransmissions_confirmation >= 1);
}

// ---- 3. refused at the sender ---------------------------------------------------------------------

// A cannot finish because B has an unconfirmed message of A's (B drops data while `mute`): A stays closing. What B
// sends meanwhile, one message and one of several blocks, ends `refused_by_peer` at B whatever the order of
// events (queued and never sent, or sent and named in the notice): B sees no message of them confirmed or timed
// out, A's application gets none. When B takes A's message the sequence ends.
static void refused_at_the_sender()
{
    std::atomic<bool> mute{ true };
    mdp::config bcfg = fast_config();
    bcfg.filter = [&mute](mdp::filter_direction dir, const mdp::endpoint&, std::span<const std::byte> d) {
        mdp::filter_verdict v;
        v.drop = dir == mdp::filter_direction::rx && mute.load() && !d.empty() && (static_cast<uint8_t>(d[0]) & 0x80) == 0;
        return v;
    };
    mdp::context a(fast_config());
    mdp::context b(bcfg);
    a.start();
    b.start();
    mdp::peer_id pb = a.connect(b.local_endpoint());
    mdp::peer_id pa = b.connect(a.local_endpoint());
    mdp::buffer small(100), large(5000);
    // A's message to B waits: B drops it. (Sent after both know each other.)
    CHECK(wait_for([&] {
        auto r = a.send(pb, small.cspan());
        return r.status == mdp::send_status::ok;
    }));
    CHECK(wait_for([&] { return b.stats_snapshot().counters.filter_rx_dropped >= 1; }));

    std::atomic<bool> result{ false };
    std::thread stopper([&] { result = a.stop(60s, 30s); });
    CHECK(wait_for([&] { return b.stats_snapshot().counters.rx_closing_packets >= 1; }));

    std::set<mdp::msg_id> mine;
    for (int i = 0; i < 4; i++) {
        auto r = b.send(pa, small.cspan());
        CHECK(r.status == mdp::send_status::ok);
        mine.insert(r.id);
    }
    auto r = b.send(pa, large.cspan());
    CHECK(r.status == mdp::send_status::ok);
    mine.insert(r.id);

    std::set<mdp::msg_id> refused;
    CHECK(wait_for([&] {
        std::vector<mdp::event> ev;
        b.poll_events(ev, 100);
        for (const auto& e : ev) {
            CHECK(e.type == mdp::event_type::refused_by_peer);
            CHECK(mine.count(e.id) == 1);
            refused.insert(e.id);
        }
        return refused.size() == mine.size();
    }));
    for (mdp::msg_id id : mine) {
        CHECK(b.message_state(pa, id) == mdp::message_status::refused_by_peer);
    }
    CHECK_EQ(b.stats_snapshot().counters.messages_refused_by_peer, mine.size());
    CHECK(!result.load());

    // B takes A's message: A's stop can end
    mute = false;
    stopper.join();
    CHECK(result);
    std::vector<mdp::received_message> out;
    a.receive(out, 16, 0ms);
    CHECK_EQ(out.size(), 0u); // nothing of what B sent was delivered
    CHECK_EQ(a.stats_snapshot().counters.messages_delivered, 0u);
    // and B's refused messages did not hold B's watermark back
    CHECK_EQ(b.stats_snapshot().peers[0].ccmid, r.id);
}

// ---- 4. an application that does not read ---------------------------------------------------------

static void application_never_reads()
{
    mdp::context a(fast_config());
    mdp::context b(fast_config());
    a.start();
    b.start();
    mdp::peer_id pa = b.connect(a.local_endpoint());
    mdp::buffer payload(100);
    std::set<mdp::msg_id> ids;
    for (int i = 0; i < 3; i++) {
        ids.insert(b.send(pa, payload.cspan()).id);
    }
    // the three are confirmed: in A's hands
    std::set<mdp::msg_id> confirmed;
    CHECK(wait_for([&] {
        std::vector<mdp::event> ev;
        b.poll_events(ev, 100);
        for (const auto& e : ev) {
            if (e.type == mdp::event_type::delivered) {
                confirmed.insert(e.id);
            }
        }
        return confirmed.size() == 3;
    }));
    CHECK_EQ(a.stats_snapshot().gauges.delivery_queue_length, 3u);

    // the application budget is short, the network budget is long: the stop ends by itself
    CHECK(!a.stop(30s, 50ms));
    auto s = a.stats_snapshot();
    CHECK_EQ(s.counters.messages_dropped_at_stop, 3u);
    CHECK_EQ(s.peers[0].counters.messages_dropped_at_stop, 3u);
    CHECK_EQ(s.gauges.delivery_queue_length, 0u);
    CHECK_EQ(s.counters.messages_delivered, 0u);
    std::vector<mdp::received_message> out;
    CHECK_EQ(a.receive(out, 16, 0ms), 0u);

    // an application budget of 0: whatever is queued is dropped at once, counted
    mdp::context c(fast_config());
    c.start();
    mdp::peer_id pc = b.connect(c.local_endpoint());
    CHECK(b.send(pc, payload.cspan()).status == mdp::send_status::ok);
    CHECK(wait_for([&] { return c.stats_snapshot().gauges.delivery_queue_length == 1; }));
    CHECK(!c.stop(30s, 0ms));
    CHECK_EQ(c.stats_snapshot().counters.messages_dropped_at_stop, 1u);

    // stopped contexts still answer
    CHECK(a.local_endpoint().port() != 0);
    CHECK(a.send(a.connect(b.local_endpoint()), payload.cspan()).status == mdp::send_status::stopped);
}

// ---- 5. invariance ------------------------------------------------------------------------------

static mdp::buffer pattern_payload(uint64_t seq, size_t size)
{
    mdp::buffer b(size);
    for (size_t i = 0; i < size; i++) {
        b.data()[i] = static_cast<std::byte>((seq * 131 + i * 7) & 0xFF);
    }
    mdp::wire::put_u64(std::span<std::byte, 8>(b.data(), 8), seq);
    return b;
}

static bool payload_ok(const mdp::buffer& b)
{
    if (b.size() < 8) {
        return false;
    }
    uint64_t seq = mdp::wire::get_u64(std::span<const std::byte, 8>(b.data(), 8));
    mdp::buffer want = pattern_payload(seq, b.size());
    for (size_t i = 8; i < b.size(); i++) {
        if (want.data()[i] != b.data()[i]) {
            return false;
        }
    }
    return true;
}

struct invariance_result
{
    std::set<mdp::msg_id> b_confirmed, b_refused, b_other, a_received;
    std::set<mdp::msg_id> a_confirmed, a_other, b_received;
    bool stop_returned_true = false;
    uint64_t dropped = 0;
    uint64_t refused_counted = 0;
    bool payloads_ok = true;
    bool no_duplicates = true;
};

// B sends `n` requests of 4 KiB (every 7th one of several blocks) to A; A answers each with 4 KiB. Both
// directions go through a seeded filter that drops, duplicates and reorders. A is stopped (budgets 30 s) the
// moment its receive filter has seen `stop_after` data datagrams. The sets are read after A's stop returned.
static invariance_result run_invariance(uint64_t seed, uint64_t stop_after, size_t n, size_t block)
{
    std::atomic<uint64_t> data_seen{ 0 };
    std::atomic<bool> trigger{ false };

    auto filter_for = [&](uint64_t s, bool counts) {
        mdp::loss_filter_config lc;
        lc.seed = s;
        lc.tx_drop = lc.rx_drop = 0.06;
        lc.tx_duplicate = lc.rx_duplicate = 0.06;
        lc.tx_reorder = lc.rx_reorder = 0.15;
        lc.max_reorder_delay = 3ms;
        auto hook = std::make_shared<mdp::loss_filter>(lc)->hook();
        return mdp::packet_filter([hook, counts, &data_seen, &trigger, stop_after](
                                      mdp::filter_direction dir, const mdp::endpoint& ep, std::span<const std::byte> d) {
            if (counts && dir == mdp::filter_direction::rx && !d.empty() && (static_cast<uint8_t>(d[0]) & 0x80) == 0 &&
                data_seen.fetch_add(1) + 1 == stop_after) {
                trigger = true;
            }
            return hook(dir, ep, d);
        });
    };
    mdp::config acfg = fast_config(block);
    mdp::config bcfg = fast_config(block);
    acfg.filter = filter_for(seed * 2, true);
    bcfg.filter = filter_for(seed * 2 + 1, false);
    mdp::context a(acfg);
    mdp::context b(bcfg);
    a.start();
    b.start();
    const mdp::peer_id pa = b.connect(a.local_endpoint());

    invariance_result res;
    std::atomic<bool> stop_done{ false };
    std::atomic<bool> app_stop{ false };
    std::mutex m;
    // A's application: takes every request and answers it; keeps taking while the stop runs.
    std::thread app([&] {
        std::vector<mdp::received_message> out;
        for (;;) {
            out.clear();
            size_t got = a.receive(out, 64, 5ms);
            for (auto& msg : out) {
                std::lock_guard<std::mutex> lock(m);
                res.payloads_ok = res.payloads_ok && payload_ok(msg.payload);
                res.no_duplicates = res.no_duplicates && res.a_received.insert(msg.id).second;
                // the answer: refused (`stopped`) once the stop began: the request is answered or not
                a.send(msg.peer, pattern_payload(msg.id, 4096).cspan());
            }
            if (got == 0 && stop_done.load()) {
                if (app_stop.load()) {
                    return;
                }
            }
        }
    });
    std::thread stopper([&] {
        while (!trigger.load()) {
            std::this_thread::yield();
        }
        res.stop_returned_true = a.stop(30s, 30s);
        stop_done = true;
    });

    for (size_t i = 0; i < n; i++) {
        size_t size = i % 7 == 6 ? 3 * block + 100 : 4096;
        auto r = b.send(pa, pattern_payload(i + 1, size).cspan());
        CHECK(r.status == mdp::send_status::ok);
    }
    stopper.join();
    app_stop = true;
    app.join();

    // every outcome A reached is published before its watermark: read them all
    std::vector<mdp::event> ev;
    while (a.poll_events(ev, 1000, 0ms) > 0) {
    }
    for (const auto& e : ev) {
        if (e.type == mdp::event_type::delivered) {
            res.a_confirmed.insert(e.id);
        } else {
            res.a_other.insert(e.id);
        }
    }
    ev.clear();
    while (b.poll_events(ev, 1000, 0ms) > 0) {
    }
    for (const auto& e : ev) {
        if (e.type == mdp::event_type::delivered) {
            res.b_confirmed.insert(e.id);
        } else if (e.type == mdp::event_type::refused_by_peer) {
            res.b_refused.insert(e.id);
        } else {
            res.b_other.insert(e.id);
        }
    }
    // B's application takes the answers that reached it (all are queued: B was never told to stop)
    std::vector<mdp::received_message> out;
    while (b.receive(out, 1000, 50ms) > 0) {
    }
    for (auto& msg : out) {
        res.payloads_ok = res.payloads_ok && payload_ok(msg.payload);
        res.no_duplicates = res.no_duplicates && res.b_received.insert(msg.id).second;
    }
    auto sa = a.stats_snapshot();
    res.dropped = sa.counters.messages_dropped_at_stop;
    res.refused_counted = sa.counters.messages_refused_closing;
    return res;
}

static void invariance()
{
    uint64_t total_confirmed = 0;
    for (uint64_t seed = 1; seed <= 4; seed++) {
        for (uint64_t stop_after : { uint64_t{ 3 }, uint64_t{ 40 }, uint64_t{ 150 } }) {
            for (size_t block : { size_t{ 1024 }, size_t{ 4096 } }) {
                auto r = run_invariance(seed, stop_after, 200, block);
                const std::string what = "seed " + std::to_string(seed) + " stop after " + std::to_string(stop_after) +
                                         " block " + std::to_string(block);
                // the promise: what the sender saw confirmed is what the application got
                if (r.b_confirmed != r.a_received) {
                    fprintf(stderr,
                            "%s: B saw %zu confirmed, A's application got %zu\n",
                            what.c_str(),
                            r.b_confirmed.size(),
                            r.a_received.size());
                    CHECK(false);
                }
                if (r.a_confirmed != r.b_received) {
                    fprintf(stderr,
                            "%s: A saw %zu answers confirmed, B's application got %zu\n",
                            what.c_str(),
                            r.a_confirmed.size(),
                            r.b_received.size());
                    CHECK(false);
                }
                if (getenv("STOP_VERBOSE")) {
                    fprintf(stderr,
                            "%s: confirmed %zu refused %zu other %zu | answers confirmed %zu | refused counted at A %lu\n",
                            what.c_str(),
                            r.b_confirmed.size(),
                            r.b_refused.size(),
                            r.b_other.size(),
                            r.a_confirmed.size(),
                            (unsigned long)r.refused_counted);
                }
                CHECK(r.payloads_ok);
                CHECK(r.no_duplicates);
                CHECK(r.stop_returned_true);
                CHECK_EQ(r.dropped, 0u);
                CHECK(r.a_other.empty()); // every answer A sent was confirmed: A waited for them
                // a message B saw refused was never delivered, and nothing is both
                for (mdp::msg_id id : r.b_refused) {
                    CHECK(r.a_received.count(id) == 0);
                    CHECK(r.b_confirmed.count(id) == 0);
                }
                total_confirmed += r.b_confirmed.size();
            }
        }
    }
    CHECK(total_confirmed > 0);
}

// ---- 6. both ends stop at once ---------------------------------------------------------------------

// A and B send to each other and both are told to stop together: each refuses the other's new messages, each waits
// for the other's watermark, and neither waits for the other to finish: both return within their budgets, and what
// either saw confirmed is what the other's application got.
static void both_ends_stop()
{
    mdp::context a(fast_config());
    mdp::context b(fast_config());
    a.start();
    b.start();
    const mdp::peer_id pb = a.connect(b.local_endpoint());
    const mdp::peer_id pa = b.connect(a.local_endpoint());
    std::atomic<bool> done{ false };
    std::set<mdp::msg_id> got_a, got_b;
    auto reader = [&](mdp::context& c, std::set<mdp::msg_id>& into) {
        return std::thread([&] {
            std::vector<mdp::received_message> out;
            while (!done.load()) {
                out.clear();
                c.receive(out, 64, 5ms);
                for (auto& m : out) {
                    into.insert(m.id);
                }
            }
        });
    };
    auto ra = reader(a, got_a);
    auto rb = reader(b, got_b);
    std::atomic<bool> go{ false };
    std::atomic<int> sent_a{ 0 }, sent_b{ 0 };
    auto sender = [&](mdp::context& c, mdp::peer_id to, std::atomic<int>& count) {
        return std::thread([&, to] {
            mdp::buffer p(4096);
            for (int i = 0; i < 400; i++) {
                if (i == 100) {
                    go = true;
                }
                c.send(to, p.cspan());
                count++;
            }
        });
    };
    auto sa = sender(a, pb, sent_a);
    auto sb = sender(b, pa, sent_b);
    while (!go.load()) {
        std::this_thread::yield();
    }
    std::atomic<bool> ok_a{ false }, ok_b{ false };
    std::thread ta([&] { ok_a = a.stop(2s, 30s); });
    std::thread tb([&] { ok_b = b.stop(2s, 30s); });
    ta.join();
    tb.join();
    sa.join();
    sb.join();
    done = true;
    ra.join();
    rb.join();
    // (a message one end sent while the other closed its socket is not confirmed and not refused: that end's
    // network budget ends the wait, so the return values are not asserted; the sets below are)
    (void)ok_a;
    (void)ok_b;
    auto confirmed = [](mdp::context& c) {
        std::set<mdp::msg_id> ids;
        std::vector<mdp::event> ev;
        while (c.poll_events(ev, 1000, 0ms) > 0) {
        }
        for (const auto& e : ev) {
            if (e.type == mdp::event_type::delivered) {
                ids.insert(e.id);
            }
        }
        return ids;
    };
    CHECK(confirmed(a) == got_b);
    CHECK(confirmed(b) == got_a);
    CHECK_EQ(a.stats_snapshot().counters.messages_dropped_at_stop, 0u);
    CHECK_EQ(b.stats_snapshot().counters.messages_dropped_at_stop, 0u);
}

// ---- 6. every peer is told ------------------------------------------------------------------------

// Nothing is outstanding when the context is told to stop, so nothing but the notices keeps the socket open. Three raw
// peers: one whose message was taken and passed by its watermark, one that only said hello, one that was connected to and
// never answered. Each finds a closing notice in its socket when stop() has returned. With `lose` the packet filter drops
// every notice: stop() has still sent one to each and does not wait for another (the next is a heartbeat delay away, which
// is longer than the budget, so waiting for it would end in false).
static void every_peer_is_told(bool lose)
{
    mdp::config cfg = fast_config();
    cfg.memory_limit = size_t{ 128 } << 20U;
    cfg.max_peers = 4;
    cfg.peer_heartbeat_delay = 60s;
    cfg.peer_heartbeat_timeout = 600s;
    std::atomic<int> lost{ 0 };
    if (lose) {
        cfg.filter = [&](mdp::filter_direction d, const mdp::endpoint&, std::span<const std::byte> datagram) {
            mdp::filter_verdict v;
            v.drop = d == mdp::filter_direction::tx &&
                     mdp::wire::parse(datagram, false, false, 1024).cls == mdp::wire::pkt_class::closing;
            lost += v.drop ? 1 : 0;
            return v;
        };
    }
    mdp::context a(cfg);
    a.start();
    raw::socket_to done(a.local_endpoint());
    raw::socket_to hello(a.local_endpoint());
    raw::socket_to silent(a.local_endpoint());

    done.send(raw::confirmation(0, {}, 0).cspan());
    done.send(raw::datagram(0, 1, raw::filled(100, 0xA1).cspan()).cspan());
    hello.send(raw::confirmation(0, {}, 0).cspan());
    a.connect(mdp::resolve("127.0.0.1", std::to_string(silent.port)));
    std::vector<mdp::received_message> out;
    CHECK(wait_for([&] {
        a.receive(out, 16, 20ms);
        return out.size() == 1 && a.peer_count() == 3;
    }));
    done.send(raw::confirmation(1, {}, a.incarnation()).cspan());
    CHECK(wait_for([&] { return a.stats_snapshot().counters.rx_packets == 4; }));

    CHECK(a.stop(30s, 0ms));

    if (lose) {
        CHECK_EQ(lost.load(), 3);
        return;
    }
    CHECK_EQ(a.stats_snapshot().counters.tx_closing_packets, 3u);
    for (raw::socket_to* r : { &done, &hello, &silent }) {
        std::vector<seen> got;
        CHECK(read_until(*r, got, [](const seen& s) { return s.p.cls == mdp::wire::pkt_class::closing; }, 1s));
    }
}

int main()
{
    scripted_sequence();
    new_peer_while_closing();
    linger_for_the_last_confirmation();
    refused_at_the_sender();
    application_never_reads();
    invariance();
    both_ends_stop();
    for (int i = 0; i < 10; i++) {
        every_peer_is_told(false);
    }
    every_peer_is_told(true);
    return CHECK_RESULT();
}
