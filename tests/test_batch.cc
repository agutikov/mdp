// The batch calls (mdp/batch.h) on pairs of instances over the loopback: what each call returns for the sequences below,
// how every way a message ends is reported by completed(), and who owns slots and views across restart, eviction, stop
// and the end of the context. No timing is asserted.
#include "check.h"

#include "mdp/buffer.h"
#include "mdp/context.h"
#include "mdp/filter.h"
#include "oracle/oracle.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <thread>
#include <vector>

using namespace std::chrono_literals;

namespace {

mdp::config node(const std::string& extra = "", uint16_t port = 0)
{
    std::string keys = "memory_limit=128M\nmax_peers=4\nlog_level=off\npeer_heartbeat_delay=5ms\n" + extra;
    if (extra.find("packet_retransmission_timeout") == std::string::npos) {
        keys += "\npacket_retransmission_timeout=20ms";
    }
    mdp::config c = mdp::config::from_string(keys);
    c.listen = mdp::resolve("127.0.0.1", std::to_string(port));
    return c;
}

template<class F>
bool wait_for(F pred, std::chrono::milliseconds limit = 30s)
{
    const auto end = std::chrono::steady_clock::now() + limit;
    while (!pred()) {
        if (std::chrono::steady_clock::now() >= end) {
            return false;
        }
        std::this_thread::sleep_for(1ms);
    }
    return true;
}

// A pair, started, the first connected to the second.
struct pair
{
    explicit pair(const std::string& keys = "") : a(node(keys)), b(node(keys))
    {
        a.start();
        b.start();
        to_b = a.connect(b.local_endpoint());
    }
    mdp::context a;
    mdp::context b;
    mdp::peer_id to_b = 0;
};

// The payload of message `id`: its size and bytes follow from it.
size_t size_of(uint64_t id)
{
    return 8 + ((id * 197) % 1017); // 8 .. 1024
}

void fill(std::byte* out, uint64_t id)
{
    for (size_t i = 0; i < size_of(id); i++) {
        out[i] = static_cast<std::byte>((id * 31) + i);
    }
}

bool holds(std::span<const std::byte> bytes, uint64_t id)
{
    if (bytes.size() != size_of(id)) {
        return false;
    }
    for (size_t i = 0; i < bytes.size(); i++) {
        if (bytes[i] != static_cast<std::byte>((id * 31) + i)) {
            return false;
        }
    }
    return true;
}

// Writes the messages first .. into the slots and commits them.
mdp::commit_result commit_filled(mdp::batch_sender& s, std::span<mdp::send_slot> slots, uint64_t first)
{
    for (size_t i = 0; i < slots.size(); i++) {
        fill(slots[i].data, first + i);
        slots[i].size = static_cast<uint32_t>(size_of(first + i));
    }
    return s.commit(slots.size());
}

// The outcomes completed() has handed out, by id; an id reported twice fails the test.
struct outcomes
{
    std::map<uint64_t, mdp::event_type> ends;
    std::array<mdp::completion, 16> ranges{};

    size_t read(mdp::batch_sender& s, std::chrono::milliseconds timeout = 0ms)
    {
        size_t ids = 0;
        const size_t n = s.completed(ranges, timeout);
        for (size_t i = 0; i < n; i++) {
            CHECK(ranges[i].count != 0);
            for (uint64_t id = ranges[i].first; id < ranges[i].first + ranges[i].count; id++) {
                CHECK(ends.emplace(id, ranges[i].outcome).second);
                ids++;
            }
        }
        return ids;
    }
    bool until(mdp::batch_sender& s, size_t total)
    {
        return wait_for([&] {
            read(s, 5ms);
            return ends.size() >= total;
        });
    }
    // Whether the ids first .. last all ended with `type`.
    [[nodiscard]] bool all(uint64_t first, uint64_t last, mdp::event_type type) const
    {
        for (uint64_t id = first; id <= last; id++) {
            const auto it = ends.find(id);
            if (it == ends.end() || it->second != type) {
                return false;
            }
        }
        return true;
    }
};

// ---- the sequences of the interface ------------------------------------------------------------------------------------

void send_and_complete()
{
    pair p;
    auto s = p.a.open_sender(p.to_b);
    CHECK(s.has_value());
    CHECK_EQ(s->capacity(), size_t{ 1024 });
    CHECK_EQ(s->peer(), p.to_b);

    mdp::claim_result c = s->claim(62);
    CHECK(c.status == mdp::send_status::ok);
    CHECK_EQ(c.slots.size(), size_t{ 62 });
    CHECK_EQ(c.slots.front().size, 0U);
    const mdp::commit_result r = commit_filled(*s, c.slots, 1);
    CHECK(r.status == mdp::send_status::ok);
    CHECK_EQ(r.first, mdp::msg_id{ 1 });
    CHECK_EQ(r.count, size_t{ 62 });

    outcomes o;
    CHECK(o.until(*s, 62));
    CHECK_EQ(o.ends.size(), size_t{ 62 });
    CHECK(o.all(1, 62, mdp::event_type::delivered));
    CHECK(p.a.message_state(p.to_b, 62) == mdp::message_status::delivered);
    std::vector<mdp::event> events;
    CHECK_EQ(p.a.poll_events(events, 100), size_t{ 0 }); // committed messages make no events

    std::vector<mdp::received_message> got;
    CHECK(wait_for([&] {
        p.b.receive(got, 100, 5ms);
        return got.size() >= 62;
    }));
    CHECK_EQ(got.size(), size_t{ 62 });
    for (const auto& m : got) {
        CHECK(holds(m.payload.cspan(), m.id));
    }
}

void room_is_bounded()
{
    pair p("max_enqueued_messages=100");
    auto s = p.a.open_sender(p.to_b);
    mdp::claim_result c = s->claim(62);
    CHECK_EQ(c.slots.size(), size_t{ 62 });
    CHECK_EQ(commit_filled(*s, c.slots, 1).count, size_t{ 62 });
    c = s->claim(62);
    CHECK_EQ(c.slots.size(), size_t{ 38 });
    const mdp::commit_result r = commit_filled(*s, c.slots, 63);
    CHECK_EQ(r.first, mdp::msg_id{ 63 });
    CHECK_EQ(r.count, size_t{ 38 });
    c = s->claim(62);
    CHECK(c.status == mdp::send_status::queue_full);
    CHECK_EQ(c.slots.size(), size_t{ 0 });
    // Also when every one is confirmed: their outcomes were not read.
    CHECK(wait_for([&] { return p.a.message_state(p.to_b, 100) == mdp::message_status::delivered; }));
    CHECK(wait_for([&] { return p.a.stats_snapshot().gauges.pending_transmissions == 0; }));
    CHECK(s->claim(62).status == mdp::send_status::queue_full);
    // send() has its own bound, the messages queued or unconfirmed, and none are.
    std::array<std::byte, 16> small{};
    const mdp::sent_message sent = p.a.send(p.to_b, small);
    CHECK(sent.status == mdp::send_status::ok);
    CHECK_EQ(sent.id, mdp::msg_id{ 101 });
    outcomes o;
    CHECK(o.until(*s, 100));
    CHECK_EQ(o.ends.size(), size_t{ 100 });
    CHECK(wait_for([&] { return p.a.message_state(p.to_b, 101) == mdp::message_status::delivered; }));
    CHECK(wait_for([&] { return s->claim(62).slots.size() == 62; }));
    // Slots held take room from send() too.
    CHECK_EQ(s->claim(100).slots.size(), size_t{ 100 });
    CHECK(p.a.send(p.to_b, small).status == mdp::send_status::queue_full);
}

void claims_are_kept_and_given_back()
{
    pair p;
    {
        auto s = p.a.open_sender(p.to_b);
        mdp::claim_result c = s->claim(62);
        std::vector<std::byte*> first;
        for (const auto& slot : c.slots) {
            first.push_back(slot.data);
        }
        const mdp::commit_result r = commit_filled(*s, c.slots.first(10), 1);
        CHECK_EQ(r.first, mdp::msg_id{ 1 });
        CHECK_EQ(r.count, size_t{ 10 });
        c = s->claim(62);
        CHECK_EQ(c.slots.size(), size_t{ 62 });
        for (size_t i = 0; i < 52; i++) {
            CHECK(c.slots[i].data == first[10 + i]);
        }
        // A claim of less than is held returns the oldest.
        CHECK_EQ(s->claim(5).slots.size(), size_t{ 5 });
        CHECK(s->claim(5).slots.front().data == first[10]);
        outcomes o;
        CHECK(o.until(*s, 10));
    } // the sender goes with 62 held
    std::array<std::byte, 16> small{};
    CHECK_EQ(p.a.send(p.to_b, small).id, mdp::msg_id{ 11 });
}

// Four times what can be held goes through a sender that holds as much as it may and commits three at a time: the slots
// that stay held keep their place in the order, their bytes and the size written into them.
void many_held_few_committed()
{
    constexpr size_t most = 16;
    pair p("max_enqueued_messages=16");
    auto s = p.a.open_sender(p.to_b);
    std::vector<std::byte*> held; // as the claims showed them, oldest first
    uint64_t committed = 0;
    outcomes o;
    while (committed < 4 * most) {
        mdp::claim_result c = s->claim(most);
        CHECK(c.slots.size() >= held.size());
        for (size_t i = 0; i < held.size(); i++) {
            CHECK(c.slots[i].data == held[i]);
            CHECK_EQ(c.slots[i].size, static_cast<uint32_t>(size_of(committed + 1 + i)));
        }
        for (size_t i = held.size(); i < c.slots.size(); i++) {
            fill(c.slots[i].data, committed + 1 + i);
            c.slots[i].size = static_cast<uint32_t>(size_of(committed + 1 + i));
            held.push_back(c.slots[i].data);
        }
        const mdp::commit_result r = s->commit(3);
        CHECK_EQ(r.first, committed + 1);
        CHECK_EQ(r.count, std::min<size_t>(3, held.size()));
        committed += r.count;
        held.erase(held.begin(), held.begin() + static_cast<std::ptrdiff_t>(r.count));
        CHECK(o.until(*s, committed));
    }
    CHECK(wait_for([&] { return p.b.stats_snapshot().counters.rx_data_packets >= committed; }));
    std::vector<mdp::received_message> got;
    while (got.size() < committed) {
        CHECK(p.b.receive(got, committed - got.size(), std::chrono::milliseconds(2000)) != 0);
    }
    for (const auto& m : got) {
        CHECK(holds(m.payload.cspan(), m.id));
    }
}

void sizes_are_checked()
{
    pair p;
    auto s = p.a.open_sender(p.to_b);
    mdp::claim_result c = s->claim(3);
    c.slots[0].size = 100;
    c.slots[1].size = 0;
    c.slots[2].size = 100;
    mdp::commit_result r = s->commit(3);
    CHECK(r.status == mdp::send_status::empty_message);
    CHECK_EQ(r.first, mdp::msg_id{ 1 });
    CHECK_EQ(r.count, size_t{ 1 });
    c = s->claim(2);
    CHECK_EQ(c.slots.size(), size_t{ 2 });
    CHECK_EQ(c.slots[0].size, 0U); // the one that was refused is still the first held
    c.slots[0].size = 1025;
    r = s->commit(2);
    CHECK(r.status == mdp::send_status::message_too_large);
    CHECK_EQ(r.count, size_t{ 0 });
    CHECK_EQ(r.first, mdp::msg_id{ 0 });
    // Nothing to commit is not an error.
    CHECK(s->commit(0).status == mdp::send_status::ok);
}

void mixed_with_the_single_calls()
{
    pair p;
    auto s = p.a.open_sender(p.to_b);
    std::array<std::byte, 16> small{};
    CHECK_EQ(p.a.send(p.to_b, small).id, mdp::msg_id{ 1 });
    CHECK_EQ(commit_filled(*s, s->claim(2).slots, 2).first, mdp::msg_id{ 2 });
    CHECK_EQ(p.a.send(p.to_b, small).id, mdp::msg_id{ 4 });
    outcomes o;
    CHECK(o.until(*s, 2));
    CHECK(o.all(2, 3, mdp::event_type::delivered));
    std::vector<mdp::event> events;
    CHECK(wait_for([&] {
        p.a.poll_events(events, 10, 5ms);
        return events.size() >= 2;
    }));
    CHECK_EQ(events.size(), size_t{ 2 });
    CHECK_EQ(events[0].id + events[1].id, mdp::msg_id{ 5 });
}

void views_are_released_in_order()
{
    pair p;
    auto r = p.b.open_receiver();
    CHECK(r.has_value());
    auto s = p.a.open_sender(p.to_b);
    CHECK_EQ(commit_filled(*s, s->claim(4).slots, 1).count, size_t{ 4 });
    CHECK(wait_for([&] { return p.b.stats_snapshot().gauges.delivery_queue_length == 4; }));

    const auto views = r->take(3);
    CHECK_EQ(views.size(), size_t{ 3 });
    for (size_t i = 0; i < views.size(); i++) {
        CHECK_EQ(views[i].id, mdp::msg_id{ i + 1 });
        CHECK(holds(views[i].payload, i + 1));
    }
    const std::vector<mdp::received_view> kept(views.begin(), views.end());
    std::vector<mdp::received_message> got;
    CHECK_EQ(p.b.receive(got, 10), size_t{ 1 });
    CHECK_EQ(got.at(0).id, mdp::msg_id{ 4 });
    CHECK(holds(got.at(0).payload.cspan(), 4));
    CHECK_EQ(p.b.stats_snapshot().gauges.delivery_queue_length, uint64_t{ 4 });
    CHECK_EQ(p.b.stats_snapshot().counters.messages_delivered, uint64_t{ 4 });
    CHECK_EQ(r->take(10).size(), size_t{ 0 });
    CHECK_EQ(r->held(), size_t{ 3 });
    CHECK_EQ(r->release(2), size_t{ 2 });
    CHECK_EQ(p.b.stats_snapshot().gauges.delivery_queue_length, uint64_t{ 2 });
    CHECK(holds(kept[2].payload, 3));
    CHECK_EQ(r->release(5), size_t{ 1 });
    CHECK_EQ(r->held(), size_t{ 0 });
    CHECK_EQ(p.b.stats_snapshot().gauges.delivery_queue_length, uint64_t{ 0 });
}

// Views held keep their bytes while many more arrive, are taken and wait.
void held_views_keep_their_bytes()
{
    pair p;
    auto r = p.b.open_receiver();
    auto s = p.a.open_sender(p.to_b);
    outcomes o;
    constexpr size_t total = 6000;
    size_t sent = 0;
    std::vector<mdp::received_view> kept;
    size_t released = 0;
    const auto done = wait_for([&] {
        if (sent < total) {
            const mdp::claim_result c = s->claim(std::min<size_t>(62, total - sent));
            sent += commit_filled(*s, c.slots, sent + 1).count;
        }
        o.read(*s);
        const auto views = r->take(100);
        kept.insert(kept.end(), views.begin(), views.end());
        // Held in blocks of about 500, and released a part at a time.
        if (kept.size() - released > 500 || (kept.size() == total && released < total)) {
            const size_t n = std::min<size_t>(kept.size() - released, 137);
            for (size_t i = released; i < released + n; i++) {
                CHECK(holds(kept[i].payload, kept[i].id));
            }
            CHECK_EQ(r->release(n), n);
            released += n;
        }
        return released == total && o.ends.size() == total;
    });
    CHECK(done);
}

// Messages larger than a block, which only send() takes, are views of their reassembled buffers.
void large_messages_are_views_too()
{
    pair p;
    auto r = p.b.open_receiver();
    mdp::buffer large(10'000);
    for (size_t i = 0; i < large.size(); i++) {
        large.span()[i] = static_cast<std::byte>(i * 7);
    }
    CHECK(p.a.send(p.to_b, large.cspan()).status == mdp::send_status::ok);
    std::vector<mdp::received_view> kept;
    CHECK(wait_for([&] {
        const auto views = r->take(10, 5ms);
        kept.insert(kept.end(), views.begin(), views.end());
        return !kept.empty();
    }));
    CHECK_EQ(kept.size(), size_t{ 1 });
    CHECK_EQ(kept[0].size, large.size());
    CHECK(kept[0].payload.empty()); // a message of several blocks is its blocks, not one span
    mdp::buffer flat(large.size());
    CHECK_EQ(mdp::linearize(kept[0], flat.span()), large.size());
    CHECK(std::ranges::equal(flat.cspan(), large.cspan()));
    CHECK_EQ(r->release(1), size_t{ 1 });
}

void one_object_each()
{
    pair p;
    CHECK(!p.a.open_sender(p.to_b + 100).has_value());
    auto s = p.a.open_sender(p.to_b);
    CHECK(s.has_value());
    CHECK(!p.a.open_sender(p.to_b).has_value());
    mdp::batch_sender moved = std::move(*s);
    CHECK_EQ(moved.claim(1).slots.size(), size_t{ 1 });
    s.reset();
    CHECK(!p.a.open_sender(p.to_b).has_value()); // the moved one is still open
    auto r = p.b.open_receiver();
    CHECK(r.has_value());
    CHECK(!p.b.open_receiver().has_value());
    r.reset();
    CHECK(p.b.open_receiver().has_value());
}

// ---- every way a message ends ------------------------------------------------------------------------------------------

uint16_t free_port()
{
    mdp::context probe(node());
    return probe.local_endpoint().port();
}

void restart_and_timeout_outcomes()
{
    const uint16_t port = free_port();
    mdp::context a(node("retransmission_retry_limit=3\nmax_backoff_doublings=1\nmax_datagrams_in_flight=8"));
    a.start();
    auto first = std::make_unique<mdp::context>(node("", port));
    first->start();
    const mdp::peer_id to_b = a.connect(first->local_endpoint());
    auto s = a.open_sender(to_b);
    // The first run confirms one message and is then gone with eight of the next in flight.
    CHECK_EQ(commit_filled(*s, s->claim(1).slots, 1).count, size_t{ 1 });
    outcomes o;
    CHECK(o.until(*s, 1));
    CHECK(o.all(1, 1, mdp::event_type::delivered));
    first->stop();
    first.reset();
    // The second run is made before the next messages are committed and only started after: making a context takes longer than
    // the sender's retries (140 ms) in a slow build, starting one does not.
    auto second = std::make_unique<mdp::context>(node("", port));
    CHECK_EQ(commit_filled(*s, s->claim(20).slots, 2).count, size_t{ 20 }); // 2 .. 21
    // A claim made before the restart stays good.
    const mdp::claim_result held = s->claim(1);
    CHECK_EQ(held.slots.size(), size_t{ 1 });
    CHECK(wait_for([&] { return a.message_state(to_b, 9) == mdp::message_status::sent; }));
    second->start();
    CHECK(o.until(*s, 21));
    CHECK(o.all(2, 9, mdp::event_type::peer_restarted)); // in flight: the outcome is unknown
    CHECK(o.all(10, 21, mdp::event_type::delivered));    // queued: sent to the new run
    CHECK_EQ(commit_filled(*s, held.slots, 22).first, mdp::msg_id{ 22 });
    CHECK(o.until(*s, 22));
    CHECK(o.all(22, 22, mdp::event_type::delivered));
    // A peer that answers nothing any more: timeouts.
    second->stop();
    second.reset();
    CHECK_EQ(commit_filled(*s, s->claim(12).slots, 23).count, size_t{ 12 });
    CHECK(o.until(*s, 34));
    CHECK(o.all(23, 34, mdp::event_type::timeout));
}

void reset_outcomes()
{
    // The receiving application takes nothing and its queue holds back every confirmation.
    pair p("max_rx_queue=16\nconfirmation_hold_percent=1\nmax_datagrams_in_flight=8\npacket_retransmission_timeout=1s");
    auto s = p.a.open_sender(p.to_b);
    CHECK_EQ(commit_filled(*s, s->claim(20).slots, 1).count, size_t{ 20 });
    CHECK(wait_for([&] { return p.a.message_state(p.to_b, 8) == mdp::message_status::sent; }));
    CHECK(p.a.reset_peer(p.b.local_endpoint()));
    outcomes o;
    CHECK(o.until(*s, 8));
    CHECK(o.all(1, 8, mdp::event_type::peer_restarted));
}

void refused_outcomes()
{
    pair p("max_rx_queue=4\nconfirmation_hold_percent=100\nmax_datagrams_in_flight=4");
    auto s = p.a.open_sender(p.to_b);
    CHECK_EQ(commit_filled(*s, s->claim(30).slots, 1).count, size_t{ 30 });
    CHECK(wait_for([&] { return p.b.stats_snapshot().gauges.delivery_queue_length == 4; }));
    std::thread closing([&] { (void)p.b.stop(2000ms, 0ms); });
    outcomes o;
    CHECK(o.until(*s, 30));
    closing.join();
    CHECK(o.all(1, 4, mdp::event_type::delivered));
    // 5 .. 8 were on their way and dropped at the full queue: refused when the closing peer saw them again, else a
    // timeout. The others were never sent: the peer said it is closing.
    for (uint64_t id = 5; id <= 8; id++) {
        CHECK(o.ends.at(id) == mdp::event_type::refused_by_peer || o.ends.at(id) == mdp::event_type::timeout);
    }
    CHECK(o.all(9, 30, mdp::event_type::refused_by_peer));
}

void mtu_outcomes()
{
    mdp::context b(node());
    b.start();
    auto mtu = std::make_shared<std::atomic<size_t>>(65'536);
    mdp::config cfg = node("max_datagrams_in_flight=4\npacket_retransmission_timeout=10s");
    cfg.mtu_source = [mtu](const mdp::endpoint&, const std::optional<mdp::endpoint>&) -> std::optional<size_t> {
        return mtu->load();
    };
    mdp::context a(cfg);
    a.start();
    const mdp::peer_id to_b = a.connect(b.local_endpoint());
    auto s = a.open_sender(to_b);
    CHECK_EQ(commit_filled(*s, s->claim(10).slots, 1).count, size_t{ 10 });
    outcomes o;
    CHECK(o.until(*s, 10));
    mtu->store(500);
    bool thrown = false;
    try {
        (void)a.connect(b.local_endpoint());
    } catch (const mdp::mtu_error&) {
        thrown = true;
    }
    CHECK(thrown);
    const mdp::claim_result c = s->claim(1);
    CHECK(c.status == mdp::send_status::datagram_exceeds_mtu);
    CHECK_EQ(c.slots.size(), size_t{ 0 });
}

void blacklisted_refuses()
{
    pair p;
    auto s = p.a.open_sender(p.to_b);
    mdp::claim_result c = s->claim(2);
    c.slots[0].size = 1;
    p.a.blacklist(p.b.local_endpoint(), true);
    CHECK(s->claim(2).status == mdp::send_status::peer_blacklisted);
    CHECK(s->commit(1).status == mdp::send_status::peer_blacklisted);
    p.a.blacklist(p.b.local_endpoint(), false);
    CHECK_EQ(s->commit(1).count, size_t{ 1 });
}

// ---- eviction, stop, the end of the context -----------------------------------------------------------------------------

void an_open_sender_keeps_its_record()
{
    pair p("peer_heartbeat_timeout=50ms");
    auto s = p.a.open_sender(p.to_b);
    CHECK(p.a.disconnect(p.to_b));
    p.b.stop();
    // The record is silent and holds nothing, but a sender is open: it stays.
    std::this_thread::sleep_for(300ms);
    CHECK(p.a.peer(p.to_b).has_value());
    s.reset();
    CHECK(wait_for([&] { return !p.a.peer(p.to_b).has_value(); }));
}

void stop_with_views_held()
{
    pair p;
    auto r = p.b.open_receiver();
    auto s = p.a.open_sender(p.to_b);
    CHECK_EQ(commit_filled(*s, s->claim(5).slots, 1).count, size_t{ 5 });
    CHECK(wait_for([&] { return p.b.stats_snapshot().gauges.delivery_queue_length == 5; }));
    const auto views = r->take(2);
    CHECK_EQ(views.size(), size_t{ 2 });
    const std::vector<mdp::received_view> kept(views.begin(), views.end());
    CHECK(!p.b.stop(1000ms, 0ms));
    CHECK_EQ(p.b.stats_snapshot().counters.messages_dropped_at_stop, uint64_t{ 3 });
    CHECK(holds(kept[0].payload, 1));
    CHECK(holds(kept[1].payload, 2));
    CHECK_EQ(r->take(10).size(), size_t{ 0 });
    CHECK_EQ(r->release(2), size_t{ 2 });
    CHECK_EQ(p.b.stats_snapshot().gauges.delivery_queue_length, uint64_t{ 0 });
}

// stop() waits for everything to be handed out, not for the views to be released.
void stop_waits_for_the_take_only()
{
    pair p;
    auto r = p.b.open_receiver();
    auto s = p.a.open_sender(p.to_b);
    CHECK_EQ(commit_filled(*s, s->claim(5).slots, 1).count, size_t{ 5 });
    CHECK(wait_for([&] { return p.b.stats_snapshot().gauges.delivery_queue_length == 5; }));
    std::thread taker([&] {
        size_t n = 0;
        CHECK(wait_for([&] {
            n += r->take(10, 5ms).size();
            return n == 5;
        }));
    });
    CHECK(p.b.stop(2000ms, 20'000ms));
    taker.join();
    CHECK_EQ(r->held(), size_t{ 5 });
}

// After a stop that returned true every committed message has its outcome, and nothing more is taken.
void stop_settles_what_was_committed()
{
    pair p;
    auto s = p.a.open_sender(p.to_b);
    std::atomic<uint64_t> committed{ 0 };
    std::atomic<bool> saw_stopped{ false };
    outcomes o;
    auto r = p.b.open_receiver();
    std::atomic<bool> taking{ true };
    std::thread taker([&] {
        while (taking) {
            r->release(r->take(256, 1ms).size());
        }
    });
    std::thread writer([&] {
        uint64_t next = 1;
        while (!saw_stopped) {
            const mdp::claim_result c = s->claim(62);
            if (c.status == mdp::send_status::stopped) {
                saw_stopped = true;
                break;
            }
            const mdp::commit_result done = commit_filled(*s, c.slots, next);
            CHECK(done.status == mdp::send_status::ok || done.status == mdp::send_status::stopped);
            next += done.count;
            committed += done.count;
            saw_stopped = done.status == mdp::send_status::stopped;
            o.read(*s);
        }
    });
    CHECK(wait_for([&] { return committed > 2000; }));
    CHECK(p.a.stop(20'000ms, 0ms));
    writer.join();
    while (o.read(*s) != 0) {
    }
    CHECK_EQ(o.ends.size(), static_cast<size_t>(committed.load()));
    CHECK(o.all(1, committed, mdp::event_type::delivered));
    taking = false;
    taker.join();
}

void objects_may_outlive_the_context()
{
    std::optional<mdp::batch_sender> s;
    std::optional<mdp::batch_receiver> r;
    mdp::received_view kept;
    {
        pair p;
        r = p.b.open_receiver();
        s = p.a.open_sender(p.to_b);
        mdp::claim_result c = s->claim(4);
        CHECK_EQ(commit_filled(*s, c.slots.first(1), 1).count, size_t{ 1 });
        CHECK(wait_for([&] { return p.b.stats_snapshot().gauges.delivery_queue_length == 1; }));
        const auto views = r->take(1);
        CHECK_EQ(views.size(), size_t{ 1 });
        kept = views.front();
        std::array<mdp::completion, 4> ranges{};
        CHECK(wait_for([&] { return s->completed(ranges, 5ms) == 1; }));
    }
    CHECK(s->claim(1).status == mdp::send_status::stopped);
    CHECK(s->commit(1).status == mdp::send_status::stopped);
    std::array<mdp::completion, 4> ranges{};
    CHECK_EQ(s->completed(ranges, 10ms), size_t{ 0 });
    CHECK(holds(kept.payload, 1));
    CHECK_EQ(r->take(1, 1ms).size(), size_t{ 0 });
    CHECK_EQ(r->release(1), size_t{ 1 });
}

// Views never released: delivery stops at max_rx_queue, nothing more is confirmed, and goes on after the release.
void unreleased_views_hold_the_room()
{
    pair p("max_rx_queue=64\nconfirmation_hold_percent=100");
    auto r = p.b.open_receiver();
    auto s = p.a.open_sender(p.to_b);
    CHECK_EQ(commit_filled(*s, s->claim(200).slots, 1).count, size_t{ 200 });
    size_t taken = 0;
    CHECK(wait_for([&] {
        taken += r->take(256, 5ms).size();
        return taken == 64 && p.b.stats_snapshot().counters.rx_queue_full != 0;
    }));
    CHECK_EQ(r->take(256).size(), size_t{ 0 });
    CHECK_EQ(r->held(), size_t{ 64 });
    outcomes o;
    CHECK(wait_for([&] {
        taken += r->take(256, 1ms).size();
        r->release(r->held());
        o.read(*s);
        return o.ends.size() == 200 && taken == 200;
    }));
    CHECK(o.all(1, 200, mdp::event_type::delivered));
}

// Held to the reference (tests/oracle/oracle.h) across restarts and stops: both ends on the batch calls, 1 datagram in 20
// of the sender lost, the receiver replaced twice while messages are committed, and the sender stopped with the last of
// them under way. A message that ended other than `delivered` has, to the reference, an unknown outcome.
void the_reference_holds_across_restarts_and_a_stop()
{
    mdp::loss_filter_config loss;
    loss.tx_drop = 0.05;
    loss.seed = 7;
    mdp::loss_filter filter(loss);
    mdp::config ca = node("max_enqueued_messages=256");
    ca.filter = filter.hook();
    mdp::context a(std::move(ca));
    a.start();
    const uint16_t port = free_port();
    const mdp::peer_id to_b = a.connect(mdp::resolve("127.0.0.1", std::to_string(port)));
    auto s = a.open_sender(to_b);
    oracle::reliable_channel channel;
    outcomes o;
    uint64_t committed = 0;
    std::thread writer([&] {
        mdp::buffer payload(1024);
        while (true) {
            const mdp::claim_result c = s->claim(62);
            if (c.status == mdp::send_status::stopped) {
                return;
            }
            if (c.status == mdp::send_status::ok) {
                const mdp::commit_result done = commit_filled(*s, c.slots, committed + 1);
                CHECK(done.count == 0 || done.first == committed + 1);
                for (uint64_t id = committed + 1; id <= committed + done.count; id++) {
                    CHECK(payload.resize(size_of(id)));
                    fill(payload.data(), id);
                    channel.sent(0, id, payload.cspan());
                }
                committed += done.count;
            }
            o.read(*s, c.status == mdp::send_status::ok ? 0ms : 1ms);
        }
    });
    for (int run = 1; run <= 3; run++) {
        mdp::context b(node("", port));
        b.start();
        auto r = b.open_receiver();
        std::atomic<bool> taking{ true };
        std::thread taker([&] {
            while (taking) {
                const auto views = r->take(256, 1ms);
                for (const auto& v : views) {
                    channel.received(0, v.id, v.payload);
                }
                r->release(views.size());
            }
        });
        const size_t before = channel.received_count();
        CHECK(wait_for([&] { return channel.received_count() >= before + 2000; }));
        if (run == 3) {
            CHECK(a.stop(20'000ms, 0ms));
        }
        // The application's budget lets the taker have everything that was confirmed.
        // The sender has stopped before the last receiver does: that one cannot have its confirmations acknowledged, which is
        // what stop() then says; nothing may be dropped unread either way.
        const bool stopped = b.stop(2'000ms, 20'000ms);
        CHECK(stopped || run == 3);
        CHECK_EQ(b.stats_snapshot().counters.messages_dropped_at_stop, uint64_t{ 0 });
        taking = false;
        taker.join();
    }
    writer.join();
    while (o.read(*s) != 0) {
    }
    CHECK_EQ(o.ends.size(), static_cast<size_t>(committed));
    size_t unknown = 0;
    for (const auto& [id, outcome] : o.ends) {
        if (outcome != mdp::event_type::delivered) {
            channel.timed_out(0, id);
            unknown++;
        }
    }
    const std::vector<std::string> problems = channel.verify(true);
    for (size_t i = 0; i < problems.size() && i < 10; i++) {
        std::fprintf(stderr, "%s\n", problems[i].c_str());
    }
    CHECK(problems.empty());
    CHECK(unknown != 0); // the restarts met messages under way
}

} // namespace

int main()
{
    send_and_complete();
    room_is_bounded();
    claims_are_kept_and_given_back();
    many_held_few_committed();
    sizes_are_checked();
    mixed_with_the_single_calls();
    views_are_released_in_order();
    held_views_keep_their_bytes();
    large_messages_are_views_too();
    one_object_each();
    restart_and_timeout_outcomes();
    reset_outcomes();
    refused_outcomes();
    mtu_outcomes();
    blacklisted_refuses();
    an_open_sender_keeps_its_record();
    stop_with_views_held();
    stop_waits_for_the_take_only();
    stop_settles_what_was_committed();
    objects_may_outlive_the_context();
    unreleased_views_hold_the_room();
    the_reference_holds_across_restarts_and_a_stop();
    return CHECK_RESULT();
}
