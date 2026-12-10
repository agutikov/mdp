// The rules that pace and repair a stream (docs/protocol.md, "Pacing and repair"), with computed counts: the limit of
// datagrams in flight, early retransmission, confirmations held back from a slow application, progress reports by count,
// the watermark by count. The windows and the peer record are driven directly with the time as an argument; the rest are
// contexts over loopback with a packet filter that names what it loses.
#include "block_table.h"
#include "check.h"

#include "mdp/config.h"
#include "mdp/context.h"
#include "peer.h"
#include "peer_world.h"
#include "receiver_window.h"
#include "sender_window.h"
#include "wire.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <span>
#include <string>
#include <thread>
#include <utility>
#include <vector>

using namespace std::chrono_literals;

namespace {

const mdp::time_point t0 = std::chrono::steady_clock::now();

mdp::time_point at(std::chrono::milliseconds d)
{
    return t0 + d;
}

template<class F>
bool wait_for(F pred, std::chrono::milliseconds limit = 30s)
{
    const auto end = std::chrono::steady_clock::now() + limit;
    while (std::chrono::steady_clock::now() < end) {
        if (pred()) {
            return true;
        }
        std::this_thread::sleep_for(2ms);
    }
    return pred();
}

// ---- the sender window ------------------------------------------------------------------------------

mdp::sender_window::params window_params(uint64_t early)
{
    mdp::sender_window::params p;
    p.retransmission_timeout = 200ms;
    p.block_size = 1024;
    p.early_distance = early;
    return p;
}

mdp::sender_window::actions confirm(mdp::sender_window& s, std::initializer_list<mdp::msg_id> ids, std::chrono::milliseconds t)
{
    std::vector<uint64_t> words;
    for (const mdp::msg_id id : ids) {
        words.push_back(mdp::wire::make_entry(mdp::wire::entry_received, id));
    }
    return s.on_entries(words, at(t));
}

std::vector<mdp::msg_id> ids_of(const std::pmr::vector<mdp::sender_window::transmission>& sent)
{
    std::vector<mdp::msg_id> out;
    out.reserve(sent.size());
    for (const auto& t : sent) {
        out.push_back(t.id);
    }
    return out;
}

// Distance 2, ids 1 to 6, id 2 lost: sent again once when id 4 is confirmed, and by its timer when that copy is lost too.
void one_lost_message_is_sent_again_early_and_once()
{
    mdp::sender_window s(window_params(2));
    for (mdp::msg_id id = 1; id <= 6; id++) {
        s.on_sent(id, std::make_shared<const mdp::buffer>(100), at(0ms));
    }
    CHECK_EQ(s.in_flight(), 6u);
    CHECK(confirm(s, { 1, 3 }, 1ms).retransmit.empty()); // ids up to 1 are far enough below 3, and 1 is confirmed
    CHECK_EQ(s.in_flight(), 4u);
    const auto early = confirm(s, { 4 }, 2ms);
    CHECK(ids_of(early.retransmit) == std::vector<mdp::msg_id>{ 2 });
    CHECK(early.retransmit.size() == 1 && early.retransmit[0].early);
    CHECK(s.take_early(early.retransmit.front(), at(2ms))); // sent
    CHECK(confirm(s, { 5, 6 }, 3ms).retransmit.empty());    // 2 was looked at: not again
    CHECK(s.next_deadline() == at(200ms));                  // the timer is where it was
    const auto timer = s.poll(at(200ms));
    CHECK(ids_of(timer.retransmit) == std::vector<mdp::msg_id>{ 2 });
    CHECK(timer.retransmit.size() == 1 && timer.retransmit[0].attempt == 1 && !timer.retransmit[0].early);
    const auto done = confirm(s, { 2 }, 201ms);
    CHECK(done.events.size() == 1 && done.events[0].retries == 2);
    CHECK_EQ(s.in_flight(), 0u);
}

void early_retransmission_can_be_turned_off()
{
    mdp::sender_window s(window_params(0));
    for (mdp::msg_id id = 1; id <= 6; id++) {
        s.on_sent(id, std::make_shared<const mdp::buffer>(100), at(0ms));
    }
    CHECK(confirm(s, { 1, 3, 4, 5, 6 }, 1ms).retransmit.empty());
}

// The early copies never shorten the time to the timeout: the retries are the timer's.
void the_timeout_does_not_come_sooner()
{
    mdp::sender_window::params p = window_params(1);
    p.max_retries = 1;
    mdp::sender_window s(p);
    for (mdp::msg_id id = 1; id <= 3; id++) {
        s.on_sent(id, std::make_shared<const mdp::buffer>(100), at(0ms));
    }
    CHECK_EQ(confirm(s, { 3 }, 1ms).retransmit.size(), 2u); // 1 and 2
    CHECK_EQ(s.poll(at(200ms)).retransmit.size(), 2u);      // the one retry
    CHECK(s.poll(at(599ms)).events.empty());                // 200 ms and then 400 ms, as without the early copies
    CHECK_EQ(s.poll(at(600ms)).events.size(), 2u);
}

// A message of 10 blocks, distance 3, block 2 lost: the report that shows block 6 sends it again.
void a_lost_block_is_sent_again_early()
{
    mdp::sender_window s(window_params(3));
    s.on_sent(1, std::make_shared<const mdp::buffer>(10 * 1024), at(0ms));
    CHECK_EQ(s.in_flight(), 0u); // no block is out yet
    CHECK_EQ(s.take(at(0ms), 32).retransmit.size(), 10u);
    CHECK_EQ(s.in_flight(), 10u);
    const auto report = [&](std::initializer_list<uint32_t> have, std::chrono::milliseconds t) {
        mdp::buffer bits(mdp::wire::window_bytes(10));
        std::ranges::fill(bits.span(), std::byte{ 0 });
        for (const uint32_t b : have) {
            bits.span()[b / 8] |= static_cast<std::byte>(1U << (b % 8));
        }
        return s.on_block_entry(1, bits.cspan(), at(t));
    };
    const auto a = report({ 0, 1, 3, 4, 5, 6 }, 1ms);
    CHECK(a.retransmit.size() == 1 && a.retransmit[0].block == 2 && a.retransmit[0].early && a.retransmit[0].multipart);
    CHECK_EQ(s.in_flight(), 4u);
    CHECK(s.take_early(a.retransmit.front(), at(1ms))); // sent
    CHECK(report({ 0, 1, 3, 4, 5, 6 }, 2ms).retransmit.empty());
    CHECK(report({ 0, 1, 3, 4, 5, 6, 7, 8, 9 }, 3ms).retransmit.empty());
    CHECK_EQ(s.in_flight(), 1u);
    const auto done = report({ 0, 1, 2, 3, 4, 5, 6, 7, 8, 9 }, 4ms);
    CHECK(done.events.size() == 1 && done.events[0].retries == 1);
    CHECK_EQ(s.in_flight(), 0u);
}

// A datagram that is confirmed before the round of sends that would repeat it is not sent, and is not counted as sent.
void a_late_datagram_is_not_counted_as_sent_again()
{
    mdp::sender_window s(window_params(2));
    for (mdp::msg_id id = 1; id <= 4; id++) {
        s.on_sent(id, std::make_shared<const mdp::buffer>(100), at(0ms));
    }
    const auto early = confirm(s, { 3, 4 }, 1ms);
    CHECK(ids_of(early.retransmit) == (std::vector<mdp::msg_id>{ 1, 2 }));
    const auto late = confirm(s, { 1 }, 1ms);
    CHECK(late.events.size() == 1 && late.events[0].retries == 0);
    CHECK(!s.take_early(early.retransmit[0], at(2ms)));
    CHECK(s.take_early(early.retransmit[1], at(2ms)));
    const auto done = confirm(s, { 2 }, 3ms);
    CHECK(done.events.size() == 1 && done.events[0].retries == 1);
}

// ---- the receiver window ----------------------------------------------------------------------------

void reports_by_count_and_entries_held()
{
    mdp::receiver_window::params p;
    p.delay = 1000ms;
    p.block_size = 1024;
    p.report_blocks = 4;
    mdp::receiver_window r(p);
    mdp::buffer block(1024);
    std::ranges::fill(block.span(), std::byte{ 0 });
    const test::by_buffer deliver([](mdp::buffer&) { return true; }, 1024);
    const auto add = [&](uint32_t b, std::chrono::milliseconds t) {
        CHECK(r.add_block({ .id = 1, .total = 20 * 1024, .block = b, .data = block.cspan() }, at(t), deliver, true) ==
              mdp::receiver_window::block_verdict::accepted);
    };
    add(0, 0ms);
    CHECK_EQ(r.poll(at(0ms), 100).size(), 1u); // the first report is at once
    add(1, 1ms);
    add(2, 1ms);
    add(3, 1ms);
    CHECK(r.poll(at(1ms), 100).empty()); // three new blocks: the next report is a delay after the last
    add(4, 2ms);
    CHECK_EQ(r.poll(at(2ms), 100).size(), 1u); // four: at once

    // Held: the one-word entries stay, due; the reports go.
    r.accept(2, at(3ms));
    add(5, 3ms);
    add(6, 3ms);
    add(7, 3ms);
    add(8, 3ms);
    const auto held = r.poll(at(3ms), 100, false);
    CHECK(held.size() == 1 && !held[0].bits.empty());
    CHECK_EQ(r.unsent(), 1u);
    const auto released = r.poll(at(50ms), 100);
    CHECK(released.size() == 1 && mdp::wire::entry_id(released[0].word) == 2 && !released[0].repeat);
    CHECK_EQ(r.unsent(), 0u);
}

// ---- the peer record: the limit in flight -----------------------------------------------------------

struct record
{
    mdp::config cfg;
    std::shared_ptr<mdp::mdp_peer> peer;
    std::vector<mdp::sender_window::event> events;
    mdp::time_point base = t0; // what the made-up times of round() and confirmed() are counted from

    explicit record(const std::string& keys = "")
    {
        cfg = mdp::config::from_string("memory_limit=128M\nmax_peers=2\nblock_size=1024\n" + keys);
        peer = make_test_peer(cfg);
        peer->established = true;
        peer->confirmed_at = t0;
    }
    void queue(size_t blocks, size_t n = 1)
    {
        for (size_t i = 0; i < n; i++) {
            mdp::msg_id id = 0;
            CHECK(peer->enqueue(std::make_shared<const mdp::buffer>(blocks * 1024), 1000, id) ==
                  mdp::mdp_peer::enqueue_result::ok);
        }
    }
    // Counts the made-up times from now, after the messages queued so far: enqueue() stamps them with the real time, so a case
    // about how long a message has waited counts from here, however long the program has run.
    void start_after_queued()
    {
        base = std::chrono::steady_clock::now();
        peer->confirmed_at = base;
    }
    // `sN` message N of one datagram, `LN.bK` block K of message N; a trailing ' a retransmission.
    std::vector<std::string> round(std::chrono::milliseconds t, size_t limit)
    {
        std::vector<mdp::mdp_peer::tx_item> items;
        peer->collect_tx(
            base + t,
            { .room = 32, .block_reserve = 16, .block_share_percent = 50, .max_span = 65536, .max_in_flight = limit },
            items,
            events);
        std::vector<std::string> out;
        for (const auto& it : items) {
            std::string s =
                it.multipart ? "L" + std::to_string(it.id) + ".b" + std::to_string(it.block) : "s" + std::to_string(it.id);
            out.push_back(s + (it.retransmission ? "'" : ""));
        }
        return out;
    }
    void confirmed(mdp::msg_id id, std::chrono::milliseconds t)
    {
        const std::vector<uint64_t> words{ mdp::wire::make_entry(mdp::wire::entry_received, id) };
        peer->on_entries(words, base + t);
    }
};

using rows = std::vector<std::string>;

void a_message_waits_for_a_place_in_flight()
{
    record r;
    r.queue(1, 10);
    CHECK(r.round(1ms, 4) == rows({ "s1", "s2", "s3", "s4" }));
    CHECK(r.round(2ms, 4).empty());
    CHECK(r.peer->state_of(5) == mdp::message_status::queued);
    r.confirmed(2, 3ms);
    CHECK(r.round(3ms, 4) == rows({ "s5" }));
    CHECK(r.round(4ms, 0) == rows({ "s6", "s7", "s8", "s9", "s10" })); // 0: no limit
}

// One free place at a time, a large message and small ones waiting: they take turns.
void the_blocks_keep_their_share_of_the_places()
{
    record r;
    r.queue(20);
    CHECK(r.round(1ms, 4) == rows({ "L1.b0", "L1.b1", "L1.b2", "L1.b3" }));
    r.queue(1, 4); // ids 2 to 5
    std::vector<std::string> taken;
    for (uint32_t b = 0; b < 4; b++) {
        mdp::buffer bits(mdp::wire::window_bytes(20));
        std::ranges::fill(bits.span(), std::byte{ 0 });
        bits.span()[0] = static_cast<std::byte>((2U << b) - 1); // blocks 0 to b
        r.peer->swin.on_block_entry(1, bits.cspan(), at(2ms));
        const auto sent = r.round(2ms, 4);
        taken.insert(taken.end(), sent.begin(), sent.end());
    }
    CHECK(taken == rows({ "s2", "L1.b4", "s3", "L1.b5" }));
}

// retransmission timeout 20 ms, 2 retries: a message ends 140 ms after it was first sent. A peer that confirms nothing for
// that long does not get the queued messages one limit at a time: they end too, never sent.
void behind_a_silent_peer_the_queued_messages_end_too()
{
    record r("packet_retransmission_timeout=20ms\nretransmission_retry_limit=2\n");
    r.queue(1, 10);
    r.start_after_queued();
    CHECK_EQ(r.round(1ms, 4).size(), 4u);
    CHECK(r.events.empty());
    CHECK_EQ(r.round(500ms, 4).size(), 4u); // the four again
    CHECK_EQ(r.events.size(), 6u);          // 5 to 10
    CHECK(std::ranges::all_of(r.events, [](const auto& e) { return e.kind == mdp::sender_window::event_kind::timeout; }));
    CHECK(r.peer->state_of(10) == mdp::message_status::timed_out);

    record alive("packet_retransmission_timeout=20ms\nretransmission_retry_limit=2\n");
    alive.queue(1, 10);
    alive.start_after_queued();
    alive.round(1ms, 4);
    alive.confirmed(1, 400ms); // something was confirmed lately: the queued ones wait their turn
    const auto sent = alive.round(500ms, 4);
    CHECK(alive.events.empty());
    CHECK(sent == rows({ "s2'", "s3'", "s4'", "s5" }));
}

// ---- contexts ---------------------------------------------------------------------------------------

// What is lost on the way out of the sender: the first `drops` transmissions of one data datagram, or its first
// transmission delayed.
struct scripted
{
    mdp::msg_id id = 0;
    uint32_t block = 0;
    int drops = 0;
    std::chrono::microseconds delay{ 0 };
    std::shared_ptr<std::atomic<int>> seen = std::make_shared<std::atomic<int>>(0);

    mdp::packet_filter hook() const
    {
        return [*this](mdp::filter_direction dir, const mdp::endpoint&, std::span<const std::byte> d) {
            mdp::filter_verdict v;
            if (dir != mdp::filter_direction::tx) {
                return v;
            }
            const auto p = mdp::wire::parse(d, false, false, mdp::block_size_small);
            if (p.cls != mdp::wire::pkt_class::data || p.h.id != id || p.h.block != block) {
                return v;
            }
            const int n = (*seen)++;
            v.drop = n < drops;
            if (n == 0) {
                v.delay = delay;
            }
            return v;
        };
    }
};

mdp::config node(const std::string& keys, uint16_t port = 0)
{
    mdp::config cfg = mdp::config::from_string("memory_limit=256M\nmax_peers=8\nlog_level=error\n" + keys);
    cfg.listen = mdp::resolve("127.0.0.1", std::to_string(port));
    return cfg;
}

// What the sender heard about its messages and what the receiving application got.
struct tally
{
    std::set<mdp::msg_id> delivered, timed_out, restarted, refused;
    std::multiset<mdp::msg_id> received;
    size_t outcomes() const { return delivered.size() + timed_out.size() + restarted.size() + refused.size(); }

    void events(mdp::context& c)
    {
        std::vector<mdp::event> ev;
        c.poll_events(ev, 100000, 0ms);
        for (const auto& e : ev) {
            if (e.type == mdp::event_type::delivered) {
                delivered.insert(e.id);
            } else if (e.type == mdp::event_type::timeout) {
                timed_out.insert(e.id);
            } else if (e.type == mdp::event_type::peer_restarted) {
                restarted.insert(e.id);
            } else if (e.type == mdp::event_type::refused_by_peer) {
                refused.insert(e.id);
            }
        }
    }
    void take(mdp::context& c, size_t max)
    {
        std::vector<mdp::received_message> in;
        c.receive(in, max, 0ms);
        for (const auto& m : in) {
            received.insert(m.id);
        }
    }
    // Every id from 1 to n exactly once.
    bool each_once(mdp::msg_id n) const
    {
        if (received.size() != n) {
            return false;
        }
        mdp::msg_id next = 1;
        return std::ranges::all_of(received, [&next](mdp::msg_id id) { return id == next++; });
    }
};

void send_n(mdp::context& a, mdp::peer_id to, size_t n, size_t size)
{
    const mdp::buffer m(size);
    for (size_t i = 0; i < n; i++) {
        CHECK(a.send(to, m.cspan()).status == mdp::send_status::ok);
    }
}

struct lossy_run
{
    mdp::counters sender;
    mdp::counters receiver;
};

// `n` messages of `size` bytes from a sender whose datagrams `what` loses; all must arrive, once each. `wanted` says when
// the counts of the receiver are complete (a delayed datagram arrives after everything is confirmed).
lossy_run run_scripted(const std::string& keys,
                       const scripted& what,
                       size_t n,
                       size_t size,
                       const std::function<bool(const mdp::counters&)>& wanted = {})
{
    mdp::config ac = node(keys);
    ac.filter = what.hook();
    mdp::context a(ac);
    mdp::context b(node(keys));
    a.start();
    b.start();
    send_n(a, a.connect(b.local_endpoint()), n, size);
    tally t;
    CHECK(wait_for([&] {
        t.events(a);
        t.take(b, n);
        return t.delivered.size() == n && t.received.size() >= n;
    }));
    if (wanted) {
        CHECK(wait_for([&] { return wanted(b.stats_snapshot().counters); }));
    }
    CHECK(t.each_once(n));
    return { .sender = a.stats_snapshot().counters, .receiver = b.stats_snapshot().counters };
}

void one_drop_is_one_early_retransmission()
{
    const auto r = run_scripted("packet_retransmission_timeout=5s\n", { .id = 10, .drops = 1 }, 300, 100);
    CHECK_EQ(r.sender.retransmissions_data, uint64_t{ 1 });
    CHECK_EQ(r.sender.tx_decided_early_retransmission_packets, uint64_t{ 1 }); // no timer
}

// The message and its early copy are lost: the timer sends it. Two retransmissions are decided, one of them early; the
// counter of what the kernel took has the one the filter let through, which is the timer's.
void the_copy_dropped_too_is_two()
{
    const auto r = run_scripted("packet_retransmission_timeout=2s\n", { .id = 10, .drops = 2 }, 300, 100);
    CHECK_EQ(r.sender.tx_decided_retransmission_packets, uint64_t{ 2 });
    CHECK_EQ(r.sender.retransmissions_data, uint64_t{ 1 });
    CHECK_EQ(r.sender.tx_decided_early_retransmission_packets, uint64_t{ 1 });
}

void a_reorder_beyond_the_distance_is_one_duplicate()
{
    const auto r =
        run_scripted("packet_retransmission_timeout=5s\n", { .id = 10, .delay = 100ms }, 300, 100, [](const mdp::counters& c) {
            return c.duplicates_dropped + c.stale_dropped >= 1;
        });
    CHECK_EQ(r.sender.retransmissions_data, uint64_t{ 1 });
    CHECK_EQ(r.sender.tx_decided_early_retransmission_packets, uint64_t{ 1 });
    CHECK_EQ(r.receiver.duplicates_dropped + r.receiver.stale_dropped, uint64_t{ 1 });
}

void a_dropped_block_is_one_early_retransmission()
{
    const auto r = run_scripted("packet_retransmission_timeout=5s\n", { .id = 1, .block = 10, .drops = 1 }, 1, 300 * 1024);
    CHECK_EQ(r.sender.retransmissions_data, uint64_t{ 1 });
    CHECK_EQ(r.sender.tx_decided_early_retransmission_packets, uint64_t{ 1 });
    CHECK_EQ(r.sender.blocks_retransmitted, uint64_t{ 1 });
}

void with_the_key_off_the_timer_repairs()
{
    const auto r = run_scripted("early_retransmission_distance=0\n", { .id = 10, .drops = 1 }, 300, 100);
    CHECK_EQ(r.sender.retransmissions_data, uint64_t{ 1 });
    CHECK_EQ(r.sender.tx_decided_early_retransmission_packets, uint64_t{ 0 });
}

// With a delay of 10 s between reports of one message, 16 places in flight move 16 blocks per delay unless the receiver
// reports by count.
void a_large_message_goes_through_a_small_limit()
{
    run_scripted("peer_heartbeat_delay=10s\nmax_datagrams_in_flight=16\nblocks_per_progress_report=4\n", {}, 2, 100 * 1024);
    // The count left at its default, which is above the limit: the receiver, configured alike, reports at half of its own.
    run_scripted("peer_heartbeat_delay=10s\nmax_datagrams_in_flight=16\n", {}, 2, 100 * 1024);
}

// The sender's watermark reaches the receiver every 4 ids although no heartbeat is due for 10 s.
void the_watermark_goes_by_count()
{
    for (const uint64_t every : { uint64_t{ 4 }, uint64_t{ 0 } }) {
        const std::string keys = "peer_heartbeat_delay=10s\nwatermark_announce_ids=" + std::to_string(every) + "\n";
        mdp::context a(node(keys));
        mdp::context b(node(keys));
        a.start();
        b.start();
        send_n(a, a.connect(b.local_endpoint()), 100, 100);
        tally t;
        CHECK(wait_for([&] {
            t.events(a);
            return t.delivered.size() == 100;
        }));
        if (every != 0) {
            CHECK(wait_for([&] { return b.stats_snapshot().gauges.pending_confirmations < every; }));
        } else {
            std::this_thread::sleep_for(100ms);
            CHECK_EQ(b.stats_snapshot().gauges.pending_confirmations, uint64_t{ 100 });
        }
    }
}

// ---- confirmations held ------------------------------------------------------------------------------

// Receive queue 64, held above 32; the sender has at most 16 in flight; its timer is far.
const std::string slow_keys = "max_rx_queue=64\nmax_datagrams_in_flight=16\npacket_retransmission_timeout=5s\n";

// Waits until the sender can send nothing more: its 16 places are taken by messages that wait unconfirmed.
bool filled(mdp::context& a, mdp::context& b)
{
    return wait_for([&] {
        return a.stats_snapshot().gauges.pending_transmissions == 16 && b.stats_snapshot().gauges.delivery_queue_length > 32;
    });
}

void a_slow_application_gets_each_message_once_and_nothing_is_sent_twice()
{
    mdp::context a(node(slow_keys));
    mdp::context b(node(slow_keys));
    a.start();
    b.start();
    send_n(a, a.connect(b.local_endpoint()), 500, 100);
    CHECK(filled(a, b));
    std::this_thread::sleep_for(100ms); // nothing moves while the application takes nothing
    CHECK(b.stats_snapshot().gauges.delivery_queue_length <= 48);
    tally t;
    t.events(a);
    CHECK(t.delivered.size() <= 32);
    uint64_t longest = 0;
    CHECK(wait_for([&] {
        longest = std::max(longest, b.stats_snapshot().gauges.delivery_queue_length);
        t.take(b, 7);
        t.events(a);
        return t.received.size() == 500 && t.delivered.size() == 500;
    }));
    CHECK(t.each_once(500));
    CHECK(longest <= 48);
    CHECK_EQ(a.stats_snapshot().counters.retransmissions_data, uint64_t{ 0 });
    CHECK_EQ(b.stats_snapshot().counters.rx_queue_full, uint64_t{ 0 });
    CHECK_EQ(b.stats_snapshot().counters.duplicates_dropped, uint64_t{ 0 });
}

void with_nothing_held_the_queue_fills_and_drops()
{
    const std::string keys = slow_keys + "confirmation_hold_percent=0\n";
    mdp::context a(node(keys));
    mdp::context b(node(keys));
    a.start();
    b.start();
    send_n(a, a.connect(b.local_endpoint()), 500, 100);
    CHECK(wait_for([&] { return b.stats_snapshot().counters.rx_queue_full > 0; }));
    CHECK_EQ(b.stats_snapshot().gauges.delivery_queue_length, uint64_t{ 64 });
}

// A closing receiver confirms what it holds: every message in its queue is reported delivered, every other refused.
void a_closing_receiver_sends_what_it_held()
{
    mdp::context a(node(slow_keys));
    mdp::context b(node(slow_keys));
    a.start();
    b.start();
    send_n(a, a.connect(b.local_endpoint()), 500, 100);
    CHECK(filled(a, b));
    tally t;
    std::thread stopping([&] { b.stop(2s, 20s); });
    CHECK(wait_for([&] {
        t.events(a);
        return t.outcomes() == 500;
    }));
    CHECK(wait_for([&] {
        t.take(b, 1000);
        return t.received.size() >= t.delivered.size();
    }));
    stopping.join();
    CHECK_EQ(t.received.size(), t.delivered.size());
    CHECK(t.delivered.size() > 32);
    CHECK_EQ(t.delivered.size() + t.refused.size(), size_t{ 500 });
    CHECK(std::ranges::all_of(t.delivered, [&](mdp::msg_id id) { return t.received.contains(id); }));
}

// The receiver goes away holding, and a new one takes its address: what was in flight ends peer_restarted, the queued
// messages go to the new run.
void a_restarted_receiver_leaves_no_message_without_an_outcome()
{
    mdp::context a(node(slow_keys));
    auto b = std::make_unique<mdp::context>(node(slow_keys));
    a.start();
    b->start();
    const mdp::endpoint address = b->local_endpoint();
    send_n(a, a.connect(address), 500, 100);
    CHECK(filled(a, *b));
    tally t;
    t.events(a);
    b.reset();
    mdp::context again(node(slow_keys, address.port()));
    again.start();
    CHECK(wait_for([&] {
        t.events(a);
        t.take(again, 1000);
        return t.outcomes() == 500;
    }));
    CHECK(t.restarted.size() <= 16);
    CHECK_EQ(t.delivered.size() + t.restarted.size(), size_t{ 500 });
    t.take(again, 1000);
    CHECK(std::ranges::all_of(t.received, [&](mdp::msg_id id) { return t.received.count(id) == 1; }));
}

// The sender goes away while its messages are held: the receiver keeps what it queued, forgets what it owed the old run,
// and confirms the new run's messages when the application has caught up.
void a_restarted_sender_is_not_owed_the_old_confirmations()
{
    mdp::context b(node(slow_keys));
    b.start();
    auto a = std::make_unique<mdp::context>(node(slow_keys));
    a->start();
    const mdp::endpoint address = a->local_endpoint();
    send_n(*a, a->connect(b.local_endpoint()), 500, 100);
    CHECK(filled(*a, b));
    a.reset();
    const uint64_t kept = b.stats_snapshot().gauges.delivery_queue_length;
    mdp::context again(node(slow_keys, address.port()));
    again.start();
    send_n(again, again.connect(b.local_endpoint()), 10, 100);
    tally t;
    CHECK(wait_for([&] {
        t.take(b, 5);
        t.events(again);
        return t.delivered.size() == 10 && t.received.size() == kept + 10;
    }));
    CHECK_EQ(b.stats_snapshot().counters.peers_restarted, uint64_t{ 1 });
}

} // namespace

int main()
{
    one_lost_message_is_sent_again_early_and_once();
    early_retransmission_can_be_turned_off();
    the_timeout_does_not_come_sooner();
    a_lost_block_is_sent_again_early();
    a_late_datagram_is_not_counted_as_sent_again();
    reports_by_count_and_entries_held();
    a_message_waits_for_a_place_in_flight();
    the_blocks_keep_their_share_of_the_places();
    behind_a_silent_peer_the_queued_messages_end_too();
    one_drop_is_one_early_retransmission();
    the_copy_dropped_too_is_two();
    a_reorder_beyond_the_distance_is_one_duplicate();
    a_dropped_block_is_one_early_retransmission();
    with_the_key_off_the_timer_repairs();
    a_large_message_goes_through_a_small_limit();
    the_watermark_goes_by_count();
    a_slow_application_gets_each_message_once_and_nothing_is_sent_twice();
    with_nothing_held_the_queue_fills_and_drops();
    a_closing_receiver_sends_what_it_held();
    a_restarted_receiver_leaves_no_message_without_an_outcome();
    a_restarted_sender_is_not_owed_the_old_confirmations();
    return CHECK_RESULT();
}
