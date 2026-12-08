// The memory of the data path: message slots and delivery blocks (src/mdp/payload_memory.h). This executable replaces the
// global operator new with one that counts (count_new.h).
//
//   1. Once a pair of instances has seen its busiest moment, their engines allocate nothing for messages of one datagram,
//      with the timing off and with all of it on: the count of all threads' allocations moves by exactly what the
//      application's one thread made. Through the batch calls (mdp/batch.h) nothing allocates at all.
//   2. A slot comes back by every way a message ends (confirmed, refused by a closing peer, the peer restarted,
//      reset_peer(), timed out after being sent, timed out while queued): max_enqueued_messages can be queued again at
//      once, one more is queue_full, and every datagram carries the bytes of its id.
//   3. A slot whose message ends while the datagrams of a round point into it is not written into before they have been
//      sent: a packet filter resets the peer and sends while the round is being built.
//   4. A retransmission that waits for a datagram of a round looks its bytes up when it goes: one whose message has ended
//      meanwhile, and whose slot another message has, is not sent.
//   5. Delivery blocks: messages of all sizes, read a few at a time, keep their bytes, and a full queue drops and takes
//      again.
#include "check.h"
#include "count_new.h"

#include "mdp/context.h"
#include "peer.h"
#include "raw_packets.h"

#include <array>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <memory>
#include <poll.h>
#include <random>
#include <string>
#include <thread>
#include <vector>

using namespace std::chrono_literals;

namespace {

constexpr size_t block = 1024;

mdp::config node(const std::string& keys)
{
    mdp::config c = mdp::config::from_string("log_level=off\n" + keys);
    c.listen = mdp::resolve("127.0.0.1", "0");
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

mdp::endpoint endpoint_of(const raw::socket_to& s)
{
    return mdp::resolve("127.0.0.1", std::to_string(s.port));
}

// The payload of the message with this id: its size and its bytes follow from the id.
size_t size_of(uint64_t id)
{
    return 1 + ((id * 197) % block);
}

void fill(std::span<std::byte> out, uint64_t id)
{
    for (size_t i = 0; i < out.size(); i++) {
        out[i] = static_cast<std::byte>((id * 31) + i);
    }
}

bool holds(std::span<const std::byte> bytes, uint64_t id)
{
    for (size_t i = 0; i < bytes.size(); i++) {
        if (bytes[i] != static_cast<std::byte>((id * 31) + i)) {
            return false;
        }
    }
    return bytes.size() == size_of(id);
}

// ---- 1. no allocation in the engines --------------------------------------------------------------------

void steady_state(const std::string& keys)
{
    constexpr int N = 3000;
    constexpr int warm = 4;
    constexpr int measured = 6;
    // Nothing is sent again within the test: every datagram is a first one. The records of the two windows are in rings
    // that grow with the widest span of ids they have seen, which depends on timing; a span of 64, the first size of a
    // ring, with the watermark announced at every advance (a round announces it ahead of its data) keeps them there.
    const std::string common = "packet_retransmission_timeout=20s\nmax_enqueued_packets=64\nwatermark_announce_ids=1\n" + keys;
    mdp::context a(node(common));
    mdp::context b(node(common));
    const mdp::peer_id to_b = a.connect(b.local_endpoint());
    const mdp::peer_id to_a = b.connect(a.local_endpoint());
    std::array<std::byte, block> payload{};
    std::vector<mdp::received_message> got_a, got_b;
    std::vector<mdp::event> events_a, events_b;
    got_a.reserve(N);
    got_b.reserve(N);
    events_a.reserve(2 * N);
    events_b.reserve(2 * N);

    const auto send_all = [&] {
        for (int i = 0; i < N; i++) {
            const size_t size = i % 3 == 0 ? block : 100;
            CHECK(a.send(to_b, std::span(payload).first(size)).status == mdp::send_status::ok);
            CHECK(b.send(to_a, std::span(payload).first(size)).status == mdp::send_status::ok);
        }
    };
    // Everything is let arrive and be confirmed before anything is taken: the queues are as long as they get. The round
    // ends when the watermarks have passed it, so the records of one round are the most the windows ever hold.
    const auto take_all = [&] {
        CHECK(wait_for([&] {
            const mdp::stats sa = a.stats_snapshot();
            const mdp::stats sb = b.stats_snapshot();
            return sa.gauges.delivery_queue_length == N && sb.gauges.delivery_queue_length == N &&
                   sa.gauges.pending_transmissions == 0 && sb.gauges.pending_transmissions == 0 &&
                   sa.gauges.pending_confirmations == 0 && sb.gauges.pending_confirmations == 0;
        }));
        size_t n_a = 0, n_b = 0, e_a = 0, e_b = 0;
        CHECK(wait_for([&] {
            got_a.clear();
            got_b.clear();
            events_a.clear();
            events_b.clear();
            n_a += a.receive(got_a, N, 0ms);
            n_b += b.receive(got_b, N, 0ms);
            e_a += a.poll_events(events_a, N, 0ms);
            e_b += b.poll_events(events_b, N, 0ms);
            return n_a == N && n_b == N && e_a == N && e_b == N;
        }));
    };

    // The first batch is queued before the engines run: the queues towards them are as long as they get.
    send_all();
    a.start();
    b.start();
    take_all();
    for (int round = 1; round < warm; round++) {
        send_all();
        take_all();
    }
    // The threads that exist are this one and the two engines.
    const uint64_t all_before = g_allocations.load();
    const uint64_t mine_before = t_allocations;
    for (int round = 0; round < measured; round++) {
        send_all();
        take_all();
    }
    const uint64_t mine = t_allocations - mine_before;
    const uint64_t all = g_allocations.load() - all_before;
    std::printf("%-40s: %d messages each way: engines %llu allocations, application %llu\n",
                keys.empty() ? "defaults" : keys.c_str(),
                N * measured,
                static_cast<unsigned long long>(all - mine),
                static_cast<unsigned long long>(mine));
    CHECK_EQ(all - mine, 0u);
    CHECK_EQ(a.stats_snapshot().counters.retransmissions_data, 0u);
    CHECK_EQ(b.stats_snapshot().counters.retransmissions_data, 0u);
    a.stop();
    b.stop();
}

// The same through the batch calls, where nothing at all is allocated: not by the engines and not by the application's
// calls.
void steady_state_batch(const std::string& keys)
{
    constexpr size_t N = 3000;
    // The first round is queued before the engines run, which makes the queues towards them as long as they get: it is
    // two chunks of such a queue (64 messages each) longer than the others.
    constexpr size_t first = N + 128;
    constexpr size_t batch = 62;
    constexpr int warm = 4;
    constexpr int measured = 6;
    // The states kept for message_state() are allocated a page at a time until the ids have gone round them once: kept
    // short here, so that the warm rounds see to it.
    const std::string common = "packet_retransmission_timeout=20s\nmax_enqueued_packets=64\nwatermark_announce_ids=1\n"
                               "max_tracked_messages=1024\n" +
                               keys;
    mdp::context a(node(common));
    mdp::context b(node(common));
    const mdp::peer_id to_b = a.connect(b.local_endpoint());
    const mdp::peer_id to_a = b.connect(a.local_endpoint());
    auto send_a = a.open_sender(to_b);
    auto send_b = b.open_sender(to_a);
    auto take_a = a.open_receiver();
    auto take_b = b.open_receiver();
    std::array<mdp::completion, 16> ranges{};

    // The outcomes are read between the commits, as an application does: how many ranges wait depends on how the
    // confirmations arrive, and the queue of them is as long as it has ever been.
    size_t done_a = 0, done_b = 0;
    const auto read = [&](mdp::batch_sender& s, size_t& done) {
        const size_t n = s.completed(ranges);
        for (size_t i = 0; i < n; i++) {
            done += ranges[i].count;
        }
    };
    const auto send_all = [&](size_t total) {
        done_a = done_b = 0;
        for (mdp::batch_sender* s : { &*send_a, &*send_b }) {
            for (size_t sent = 0; sent < total;) {
                read(*send_a, done_a);
                read(*send_b, done_b);
                const mdp::claim_result c = s->claim(std::min(batch, total - sent));
                CHECK(!c.slots.empty());
                for (auto& slot : c.slots) {
                    slot.size = static_cast<uint32_t>(sent % 3 == 0 ? block : 100);
                    slot.data[0] = std::byte{ 1 };
                }
                const mdp::commit_result r = s->commit(c.slots.size());
                CHECK_EQ(r.count, c.slots.size());
                sent += r.count;
                if (r.count == 0) {
                    return;
                }
            }
        }
    };
    const auto take_all = [&](size_t total) {
        CHECK(wait_for([&] {
            read(*send_a, done_a);
            read(*send_b, done_b);
            return done_a == total && done_b == total;
        }));
        size_t n_a = 0, n_b = 0;
        CHECK(wait_for([&] {
            const size_t in_a = take_a->take(256).size();
            CHECK_EQ(take_a->release(in_a), in_a);
            const size_t in_b = take_b->take(256).size();
            CHECK_EQ(take_b->release(in_b), in_b);
            n_a += in_a;
            n_b += in_b;
            return n_a == total && n_b == total;
        }));
    };

    send_all(first);
    a.start();
    b.start();
    take_all(first);
    for (int round = 1; round < warm; round++) {
        send_all(N);
        take_all(N);
    }
    const uint64_t all_before = g_allocations.load();
    for (int round = 0; round < measured; round++) {
        send_all(N);
        take_all(N);
    }
    const uint64_t all = g_allocations.load() - all_before;
    std::printf("%-40s: %zu messages each way through the batch calls: %llu allocations\n",
                keys.empty() ? "defaults" : keys.c_str(),
                N * measured,
                static_cast<unsigned long long>(all));
    CHECK_EQ(all, 0u);
    CHECK_EQ(a.stats_snapshot().counters.retransmissions_data, 0u);
    CHECK_EQ(b.stats_snapshot().counters.retransmissions_data, 0u);
    a.stop();
    b.stop();
}

// ---- 2, 3. slots ---------------------------------------------------------------------------------------

// Reads what the raw socket has: every data datagram carries the bytes of its id. Returns how many there were.
size_t check_data(const raw::socket_to& r, std::chrono::milliseconds wait)
{
    std::array<std::byte, 2048> d{};
    size_t n = 0;
    pollfd p{ .fd = r.fd, .events = POLLIN, .revents = 0 };
    while (::poll(&p, 1, static_cast<int>(wait.count())) == 1) {
        const ssize_t got = ::recv(r.fd, d.data(), d.size(), 0);
        if (got < static_cast<ssize_t>(mdp::wire::header_size)) {
            break;
        }
        const auto h =
            mdp::wire::decode_header(std::span<const std::byte, mdp::wire::header_size>(d.data(), mdp::wire::header_size));
        if ((h.flags & mdp::wire::flag_service) == 0) {
            n++;
            CHECK(holds(std::span<const std::byte>(d).subspan(mdp::wire::header_size,
                                                              static_cast<size_t>(got) - mdp::wire::header_size),
                        h.id));
        }
    }
    return n;
}

struct pair_with_raw
{
    static constexpr size_t most = 4;

    mdp::context a;
    raw::socket_to r;
    mdp::peer_id peer;
    uint64_t next = 1; // the id the next message gets
    std::array<std::byte, block> payload{};

    explicit pair_with_raw(mdp::config cfg) : a(std::move(cfg)), r(a.local_endpoint()), peer(a.connect(endpoint_of(r))) {}

    mdp::send_status send_one()
    {
        const std::span<std::byte> bytes = std::span(payload).first(size_of(next));
        fill(bytes, next);
        const mdp::sent_message s = a.send(peer, bytes);
        if (s.status == mdp::send_status::ok) {
            CHECK_EQ(s.id, next);
            next++;
        }
        return s.status;
    }

    void send_most()
    {
        for (size_t i = 0; i < most; i++) {
            CHECK(send_one() == mdp::send_status::ok);
        }
    }

    void fill_up()
    {
        send_most();
        CHECK(send_one() == mdp::send_status::queue_full);
    }

    void expect_events(mdp::event_type type)
    {
        std::vector<mdp::event> events;
        CHECK(wait_for([&] {
            a.poll_events(events, 100, 1ms);
            return events.size() >= most;
        }));
        CHECK_EQ(events.size(), most);
        for (const mdp::event& e : events) {
            CHECK(e.type == type);
        }
    }

    void sent_on_the_wire()
    {
        size_t n = 0;
        CHECK(wait_for([&] {
            n += check_data(r, 1ms);
            return n >= most;
        }));
    }
};

std::string most_key()
{
    return "max_enqueued_messages=" + std::to_string(pair_with_raw::most) + "\n";
}

void every_end_gives_the_slot_back()
{
    pair_with_raw t(node(most_key() + "packet_retransmission_timeout=60s\npeer_heartbeat_delay=60s\n"));
    t.a.start();
    const uint64_t run = t.a.incarnation();
    t.r.send(raw::confirmation(0, {}, run).cspan());

    // Confirmed.
    for (int again = 0; again < 20; again++) {
        const uint64_t first = t.next;
        t.fill_up();
        t.sent_on_the_wire();
        t.r.send(
            raw::confirmation(
                0, { raw::received(first), raw::received(first + 1), raw::received(first + 2), raw::received(first + 3) }, run)
                .cspan());
        t.expect_events(mdp::event_type::delivered);
    }

    // The peer restarted: a greater incarnation.
    t.fill_up();
    t.sent_on_the_wire();
    const uint64_t newer = mdp::wire::make_incarnation(1'800'000'000'000, 1);
    t.r.send(raw::confirmation(0, {}, run, newer).cspan());
    t.expect_events(mdp::event_type::peer_restarted);
    t.fill_up();
    t.sent_on_the_wire();

    // reset_peer().
    CHECK(t.a.reset_peer(endpoint_of(t.r)));
    t.expect_events(mdp::event_type::peer_restarted);
    t.r.send(raw::confirmation(0, {}, t.a.incarnation(), newer).cspan()); // it still answers the run before: ignored
    t.fill_up();
    t.a.stop();
}

void refused_gives_the_slot_back()
{
    pair_with_raw t(node(most_key() + "packet_retransmission_timeout=60s\npeer_heartbeat_delay=60s\n"));
    t.a.start();
    const uint64_t run = t.a.incarnation();
    t.r.send(raw::confirmation(0, {}, run).cspan());
    t.fill_up();
    t.sent_on_the_wire();
    std::array<std::byte, 8 * 5> notice{};
    const std::array<uint64_t, 4> ids{ 1, 2, 3, 4 };
    mdp::wire::encode_closing(notice, raw::peer_incarnation, ids);
    t.r.send(raw::datagram(mdp::wire::flag_service | mdp::wire::service_closing, run, notice).cspan());
    t.expect_events(mdp::event_type::refused_by_peer);
    // Nothing new is sent to a closing peer: a message ends when the engine takes it, and its slot comes back too.
    for (int again = 0; again < 200; again++) {
        t.send_most();
        t.expect_events(mdp::event_type::refused_by_peer);
    }
    t.a.stop();
}

void timeouts_give_the_slot_back()
{
    const std::string keys = most_key() + "packet_retransmission_timeout=20ms\nretransmission_retry_limit=1\n";
    // Sent and never confirmed.
    {
        pair_with_raw t(node(keys));
        t.a.start();
        t.r.send(raw::confirmation(0, {}, t.a.incarnation()).cspan());
        for (int again = 0; again < 3; again++) {
            t.fill_up();
            t.sent_on_the_wire();
            t.expect_events(mdp::event_type::timeout);
        }
        check_data(t.r, 1ms);
        t.a.stop();
    }
    // Never sent: the peer does not answer.
    {
        pair_with_raw t(node(keys));
        t.a.start();
        for (int again = 0; again < 3; again++) {
            t.fill_up();
            t.expect_events(mdp::event_type::timeout);
        }
        CHECK_EQ(check_data(t.r, 1ms), 0u);
        t.a.stop();
    }
}

void a_slot_is_not_written_while_a_round_points_into_it()
{
    mdp::config cfg = node(most_key() + "packet_retransmission_timeout=60s\npeer_heartbeat_delay=60s\n");
    pair_with_raw* them = nullptr;
    std::atomic<bool> once{ false };
    std::atomic<int> in_the_round{ -1 }; // the status of the send() inside the round
    cfg.filter = [&](mdp::filter_direction direction, const mdp::endpoint&, std::span<const std::byte> datagram) {
        const bool data = direction == mdp::filter_direction::tx && datagram.size() > mdp::wire::header_size &&
                          (datagram[0] & std::byte{ mdp::wire::flag_service }) == std::byte{ 0 };
        if (data && !once.exchange(true)) {
            CHECK(them->a.reset_peer(endpoint_of(them->r)));
            in_the_round = static_cast<int>(them->send_one());
        }
        return mdp::filter_verdict{};
    };
    pair_with_raw t(std::move(cfg));
    them = &t;
    t.fill_up(); // queued before the peer has answered: they go in one round
    t.a.start();
    t.r.send(raw::confirmation(0, {}, t.a.incarnation()).cspan());
    t.sent_on_the_wire(); // each with its own bytes
    t.expect_events(mdp::event_type::peer_restarted);
    // All four slots were still the round's when the filter sent.
    CHECK_EQ(in_the_round.load(), static_cast<int>(mdp::send_status::queue_full));
    CHECK(wait_for([&] { return t.send_one() == mdp::send_status::ok; }));
    t.a.stop();
}

// ---- 4. a retransmission that waited -------------------------------------------------------------------

void a_waiting_retransmission_of_an_ended_message_is_not_sent()
{
    mdp::config cfg;
    cfg.block_size = block;
    cfg.max_enqueued_messages = 4;
    cfg.packet_retransmission_timeout = 100ms;
    auto peer = std::make_shared<mdp::mdp_peer>(
        0,
        mdp::resolve("127.0.0.1", "9"),
        cfg,
        std::make_shared<mdp::reassembly_budget>(cfg.max_reassembly_bytes, cfg.max_incomplete_messages),
        1,
        nullptr);
    peer->established = true;
    const auto t0 = std::chrono::steady_clock::now();
    std::array<std::byte, block> payload{};
    uint64_t next = 1;
    const auto queue = [&](size_t n) {
        for (size_t i = 0; i < n; i++) {
            const std::span<std::byte> bytes = std::span(payload).first(size_of(next));
            fill(bytes, next);
            mdp::msg_id id = 0;
            CHECK(peer->enqueue(bytes, nullptr, cfg.max_enqueued_messages, id) == mdp::mdp_peer::enqueue_result::ok);
            next++;
        }
        peer->take_send_queue();
    };
    const auto round = [&](std::chrono::milliseconds at, size_t room) {
        std::vector<mdp::mdp_peer::tx_item> items;
        std::vector<mdp::sender_window::event> events;
        peer->collect_tx(t0 + at,
                         { .room = room, .block_reserve = 1, .block_share_percent = 50, .max_span = 65536, .max_in_flight = 0 },
                         items,
                         events);
        std::vector<uint64_t> ids;
        for (const auto& it : items) {
            CHECK(it.slot != nullptr && holds({ it.slot, it.size }, it.id));
            ids.push_back(it.id);
        }
        return ids;
    };
    queue(4);
    CHECK((round(0ms, 8) == std::vector<uint64_t>{ 1, 2, 3, 4 }));
    CHECK((round(150ms, 1) == std::vector<uint64_t>{ 1 })); // 2, 3 and 4 wait
    const std::array<uint64_t, 3> confirmed{ raw::received(2), raw::received(3), raw::received(4) };
    CHECK_EQ(peer->on_entries(confirmed, t0 + 160ms).events.size(), 3u);
    queue(3); // into the slots of 2, 3 and 4
    CHECK((round(170ms, 8) == std::vector<uint64_t>{ 5, 6, 7 }));
}

// ---- 5. delivery blocks --------------------------------------------------------------------------------

void delivery_keeps_the_bytes()
{
    constexpr size_t bound = 256;
    mdp::context b(node("max_rx_queue=" + std::to_string(bound) + "\n"));
    raw::socket_to r(b.local_endpoint());
    b.start();
    std::array<std::byte, block> payload{};
    uint64_t sent = 0;
    const auto send = [&](uint64_t id) {
        const std::span<std::byte> bytes = std::span(payload).first(size_of(id));
        fill(bytes, id);
        r.send(raw::datagram(0, id, bytes).cspan());
        sent++;
    };
    const auto arrived = [&] { return wait_for([&] { return b.stats_snapshot().counters.rx_data_packets == sent; }); };
    std::vector<mdp::received_message> got;
    uint64_t taken = 0;
    const auto take = [&](size_t n) {
        got.clear();
        const size_t k = b.receive(got, n, 0ms);
        for (const auto& m : got) {
            CHECK(holds(m.payload.cspan(), m.id));
        }
        taken += k;
        return k;
    };
    // Some in, some out, at random: the blocks go round the chunks many times, at every fill.
    std::mt19937 rng(7);
    uint64_t id = 0;
    for (int step = 0; step < 300; step++) {
        const size_t room = bound - (id - taken);
        const size_t in = std::min<size_t>(rng() % 80, room);
        for (size_t i = 0; i < in; i++) {
            send(++id);
        }
        CHECK(arrived());
        take(rng() % 90);
    }
    while (take(bound) != 0) {
    }
    CHECK_EQ(taken, id);
    // Full: what does not fit is dropped unconfirmed and is taken when it comes again.
    const uint64_t first = id + 1;
    for (uint64_t i = first; i < first + bound + 20; i++) {
        send(i);
    }
    CHECK(arrived());
    CHECK_EQ(b.stats_snapshot().counters.rx_queue_full, 20u);
    CHECK_EQ(take(bound + 20), bound);
    for (uint64_t i = first + bound; i < first + bound + 20; i++) {
        send(i);
    }
    CHECK(arrived());
    CHECK_EQ(take(bound), 20u);
    b.stop();
}

} // namespace

int main()
{
    steady_state("");
    steady_state("checksum=crc32c\nlatency_histograms=true\nrecovery_histograms=true\nmessage_trace_capacity=256\n");
    steady_state("send_segmentation=false\nreceive_coalescing=false\n");
    steady_state_batch("");
    steady_state_batch("checksum=crc32c\nlatency_histograms=true\nrecovery_histograms=true\nmessage_trace_capacity=256\n");
    every_end_gives_the_slot_back();
    refused_gives_the_slot_back();
    timeouts_give_the_slot_back();
    a_slot_is_not_written_while_a_round_points_into_it();
    a_waiting_retransmission_of_an_ended_message_is_not_sent();
    delivery_keeps_the_bytes();
    return CHECK_RESULT();
}
