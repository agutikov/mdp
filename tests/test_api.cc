// The messaging API: peers and pinning, send / send_batch, receive, events,
// message states, errors and threads.
#include "check.h"

#include "mdp/context.h"

#include <atomic>
#include <chrono>
#include <cstring>
#include <memory>
#include <set>
#include <span>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

using namespace std::chrono_literals;

static mdp::config loopback_config()
{
    mdp::config cfg;
    cfg.listen = mdp::resolve("127.0.0.1", "0");
    return cfg;
}

// A view of the characters of `s`; valid while `s` lives (a temporary lasts for the call).
static std::span<const std::byte> bytes(const std::string& s)
{
    return std::as_bytes(std::span<const char>(s));
}

static std::string text(const mdp::buffer& v)
{
    return std::string(reinterpret_cast<const char*>(v.data()), v.size());
}

template<class F>
static bool wait_for(F pred, std::chrono::milliseconds limit = 10s)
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

// Pinning: connect() pins, disconnect() unpins; with the default timeout
// nothing is evicted during the test (eviction itself: test_reliable).
static void peers_and_pinning()
{
    std::atomic<int> evictions{ 0 };
    mdp::config cfg = loopback_config();
    cfg.on_peer_evicted = [&](mdp::peer_id, const mdp::endpoint&) { evictions++; };
    mdp::context c(cfg);
    c.start();
    mdp::context other(loopback_config());

    CHECK(c.peers().empty());
    mdp::peer_id a = c.connect(other.local_endpoint());
    CHECK_EQ(c.connect(other.local_endpoint()), a); // same address, same peer
    mdp::endpoint e2(asio::ip::make_address_v4("127.0.0.1"), 9);
    mdp::peer_id b = c.connect(e2);
    CHECK(a != b);
    CHECK_EQ(c.peer_count(), 2u);
    CHECK_EQ(c.peers(mdp::peer_selection::connected).size(), 2u);
    CHECK_EQ(c.peers(mdp::peer_selection::active).size(), 0u); // nothing heard from them

    auto info = c.peer(a);
    CHECK(info && info->address == other.local_endpoint() && info->connected && !info->blacklisted);
    CHECK(!c.peer(9999).has_value());

    CHECK(c.disconnect(a));
    CHECK(!c.disconnect(9999));
    CHECK_EQ(c.peers(mdp::peer_selection::connected).size(), 1u);
    CHECK_EQ(c.peers(mdp::peer_selection::all).size(), 2u);
    CHECK(!c.peer(a)->connected);
    // an unpinned peer keeps its record and its id for now
    CHECK_EQ(c.connect(other.local_endpoint()), a);
    CHECK(c.peer(a)->connected);

    // A peer that talks to us becomes active, is not pinned.
    other.start();
    mdp::peer_id from_c = other.connect(c.local_endpoint());
    CHECK(other.send(from_c, bytes("hi")).status == mdp::send_status::ok);
    CHECK(wait_for([&] { return c.peers(mdp::peer_selection::active).size() == 1; }));
    CHECK_EQ(c.peers(mdp::peer_selection::all).size(), 2u);
    CHECK_EQ(c.peers(mdp::peer_selection::active)[0].id, a);

    // A datagram from an unknown address creates an unpinned peer.
    mdp::context stranger(loopback_config());
    stranger.start();
    stranger.send(stranger.connect(c.local_endpoint()), bytes("hello"));
    CHECK(wait_for([&] { return c.peer_count() == 3; }));
    CHECK_EQ(c.peers(mdp::peer_selection::connected).size(), 2u);

    CHECK_EQ(evictions.load(), 0);
}

// The list of peers and the statistics name them in the order of their ids.
static void peers_in_id_order()
{
    mdp::context c(loopback_config());
    for (uint16_t port = 40; port > 20; port--) {
        c.connect(mdp::endpoint(asio::ip::make_address_v4("127.0.0.1"), port));
    }
    const auto listed = c.peers(mdp::peer_selection::all);
    const auto counted = c.stats_snapshot().peers;
    CHECK_EQ(listed.size(), 20u);
    CHECK_EQ(counted.size(), 20u);
    for (size_t i = 1; i < listed.size() && i < counted.size(); i++) {
        CHECK(listed[i - 1].id < listed[i].id);
        CHECK(counted[i - 1].id < counted[i].id);
    }
}

// Every state of a message and every way a record of the trace ends has a name of its own.
static void names_of_states_and_records()
{
    using ms = mdp::message_status;
    using rk = mdp::record_kind;
    std::set<std::string> states;
    for (auto s : { ms::unknown,
                    ms::queued,
                    ms::sent,
                    ms::received_by_peer,
                    ms::delivered_by_peer,
                    ms::timed_out,
                    ms::refused_by_peer,
                    ms::peer_restarted,
                    ms::datagram_exceeds_mtu }) {
        states.insert(mdp::to_string(s));
    }
    CHECK_EQ(states.size(), 9u);
    CHECK(!states.count("?"));
    std::set<std::string> records;
    for (auto k :
         { rk::confirmed, rk::timed_out, rk::peer_restarted, rk::refused_by_peer, rk::datagram_exceeds_mtu, rk::received }) {
        records.insert(mdp::to_string(k));
    }
    CHECK_EQ(records.size(), 6u);
    CHECK(!records.count("?"));
}

static void blacklisting()
{
    mdp::context a(loopback_config());
    mdp::context b(loopback_config());
    a.start();
    b.start();
    mdp::peer_id ab = a.connect(b.local_endpoint());
    mdp::peer_id ba = b.connect(a.local_endpoint());

    b.blacklist(a.local_endpoint());
    CHECK(b.peer(ba)->blacklisted);
    CHECK(b.send(ba, bytes("x")).status == mdp::send_status::peer_blacklisted);
    CHECK(a.send(ab, bytes("dropped")).status == mdp::send_status::ok);
    std::this_thread::sleep_for(300ms);
    std::vector<mdp::received_message> in;
    CHECK_EQ(b.receive(in, 10), 0u);

    b.blacklist(a.local_endpoint(), false);
    CHECK(!b.peer(ba)->blacklisted);
    CHECK(a.send(ab, bytes("accepted")).status == mdp::send_status::ok);
    // a had no answer from b while it was blacklisted, so the first message waited with the second:
    // both arrive once b answers (a message is not sent before the peer answered).
    std::set<std::string> got;
    for (int i = 0; i < 50 && got.size() < 2; i++) {
        in.clear();
        b.receive(in, 10, 100ms);
        for (auto& m : in) {
            got.insert(text(m.payload));
        }
    }
    CHECK(got == (std::set<std::string>{ "dropped", "accepted" }));
}

// An address the socket cannot reach is refused by both calls that make a record, and the instance goes on.
static void addresses_that_are_not_ipv4()
{
    mdp::context a(loopback_config());
    a.start();
    const mdp::endpoint v6 = mdp::resolve("::1", "9");
    auto refused = [](auto call) {
        try {
            call();
        } catch (const std::invalid_argument&) {
            return true;
        }
        return false;
    };
    CHECK(refused([&] { a.connect(v6); }));
    CHECK(refused([&] { a.blacklist(v6); }));
    CHECK(refused([&] { a.blacklist(v6, false); }));
    CHECK_EQ(a.peer_count(), 0u);
    CHECK(!a.failed());
}

// Durations that no clock reaches, as a configuration string and as the largest value of the type, mean never:
// nothing times out, is sent again or goes silent.
static void durations_of_ages()
{
    mdp::config parsed = mdp::config::from_string("delivery_timeout=10000000000s;peer_heartbeat_timeout=10000000000s;"
                                                  "packet_retransmission_timeout=10000000000s;reassembly_timeout=10000000000s");
    parsed.listen = loopback_config().listen;
    mdp::config largest = loopback_config();
    largest.delivery_timeout = largest.peer_heartbeat_timeout = std::chrono::milliseconds::max();
    largest.packet_retransmission_timeout = largest.reassembly_timeout = std::chrono::milliseconds::max();
    for (const mdp::config& cfg : { parsed, largest }) {
        mdp::context a(cfg);
        mdp::context b(cfg);
        a.start();
        b.start();
        const mdp::peer_id ab = a.connect(b.local_endpoint());
        const auto sent = a.send(ab, bytes("never taken"));
        CHECK(sent.status == mdp::send_status::ok);
        CHECK(wait_for([&] { return a.message_state(ab, sent.id) == mdp::message_status::received_by_peer; }));
        std::vector<mdp::event> events;
        a.poll_events(events, 16, 500ms);
        for (const auto& e : events) {
            CHECK(e.type != mdp::event_type::delivery_timeout && e.type != mdp::event_type::timeout);
        }
        CHECK(a.message_state(ab, sent.id) == mdp::message_status::received_by_peer);
        CHECK_EQ(a.stats_snapshot().counters.retransmissions_data, 0u);
        CHECK_EQ(a.peers(mdp::peer_selection::active).size(), 1u);
    }
}

static void send_errors_and_limits()
{
    mdp::config cfg = loopback_config();
    cfg.max_enqueued_messages = 3;
    cfg.max_message_size = 1024;
    mdp::context c(cfg); // not started: messages stay queued
    mdp::context other(loopback_config());
    mdp::peer_id p = c.connect(other.local_endpoint());

    CHECK(c.send(12345, bytes("x")).status == mdp::send_status::unknown_peer);
    CHECK(c.send(p, {}).status == mdp::send_status::empty_message);
    CHECK(c.send(p, mdp::buffer(1025).cspan()).status == mdp::send_status::message_too_large);
    CHECK(c.send(p, mdp::buffer(1024).cspan()).status == mdp::send_status::ok);

    auto r2 = c.send(p, bytes("b"));
    auto r3 = c.send(p, bytes("c"));
    CHECK_EQ(r2.id, 2u);
    CHECK_EQ(r3.id, 3u);
    auto full = c.send(p, bytes("d"));
    CHECK(full.status == mdp::send_status::queue_full);
    CHECK_EQ(full.id, 0u);
    CHECK(c.message_state(p, 1) == mdp::message_status::queued);
    CHECK(c.message_state(p, 4) == mdp::message_status::unknown);
    CHECK(c.message_state(999, 1) == mdp::message_status::unknown);

    // A failed send does not take an id: the next one that fits gets 4.
    c.start();
    other.start(); // confirms: the three messages leave the limit
    CHECK(wait_for([&] { return c.message_state(p, 3) == mdp::message_status::received_by_peer; }));
    CHECK(c.send(p, bytes("e")).id == 4u);

    c.stop();
    CHECK(c.send(p, bytes("f")).status == mdp::send_status::stopped);
    std::vector<mdp::received_message> in;
    std::vector<mdp::event> ev;
    c.receive(in, 1, 5s); // returns at once: stopped
    c.poll_events(ev, 1, 5s);
}

// One message to N peers: N independent ids and N independent events.
static void one_message_to_many()
{
    constexpr int N = 3;
    mdp::context tx(loopback_config());
    std::vector<std::unique_ptr<mdp::context>> rx;
    std::vector<mdp::peer_id> ids;
    for (int i = 0; i < N; i++) {
        rx.push_back(std::make_unique<mdp::context>(loopback_config()));
        rx.back()->start();
        ids.push_back(tx.connect(rx.back()->local_endpoint()));
    }
    tx.start();

    // Peer 0 already has one message, so its next id is 2 while the others' is 1.
    CHECK_EQ(tx.send(ids[0], bytes("first")).id, 1u);
    auto res = tx.send(ids, bytes("to all"));
    CHECK_EQ(res.size(), size_t(N));
    CHECK_EQ(res[0].id, 2u);
    CHECK_EQ(res[1].id, 1u);
    CHECK_EQ(res[2].id, 1u);
    for (int i = 0; i < N; i++) {
        CHECK(res[i].status == mdp::send_status::ok);
        CHECK_EQ(res[i].peer, ids[i]);
    }

    // send_batch: two messages, each to its own set, results message by message.
    std::vector<mdp::peer_id> p01{ ids[0], ids[1] };
    std::vector<mdp::peer_id> p2{ ids[2] };
    const std::string s1 = "batch one";
    auto m1 = bytes(s1);
    const std::string s2 = "batch two";
    auto m2 = bytes(s2);
    std::vector<mdp::outgoing_message> batch{ { p01, m1 }, { p2, m2 } };
    auto bres = tx.send_batch(batch);
    CHECK_EQ(bres.size(), 3u);
    CHECK_EQ(bres[0].id, 3u);
    CHECK_EQ(bres[1].id, 2u);
    CHECK_EQ(bres[2].id, 2u);

    // Events: one received_by_peer per (peer, id), 7 in all.
    std::set<std::pair<mdp::peer_id, mdp::msg_id>> seen;
    std::vector<mdp::event> ev;
    CHECK(wait_for([&] {
        tx.poll_events(ev, 100, 50ms);
        return ev.size() >= 7;
    }));
    for (auto& e : ev) {
        CHECK(e.type == mdp::event_type::received_by_peer);
        CHECK(seen.insert({ e.peer, e.id }).second); // no event twice
    }
    CHECK_EQ(seen.size(), 7u);
    for (int i = 0; i < N; i++) {
        CHECK(tx.message_state(ids[i], 1) == mdp::message_status::received_by_peer);
    }
    auto all0 = tx.message_states(ids[0]);
    CHECK_EQ(all0.size(), 3u);
    std::vector<mdp::msg_id> q{ 3, 4, 1 };
    auto st = tx.message_states(ids[0], q);
    CHECK(st[0] == mdp::message_status::received_by_peer);
    CHECK(st[1] == mdp::message_status::unknown);
    CHECK(st[2] == mdp::message_status::received_by_peer);

    // Each receiver got its own messages with the sender's ids.
    std::vector<mdp::received_message> in;
    CHECK(wait_for([&] {
        rx[0]->receive(in, 10);
        return in.size() >= 3;
    }));
    CHECK_EQ(in.size(), 3u);
    CHECK_EQ(text(in[0].payload), std::string("first"));
    CHECK_EQ(in[0].id, 1u);
    CHECK_EQ(text(in[1].payload), std::string("to all"));
    CHECK_EQ(in[1].id, 2u);
    CHECK_EQ(text(in[2].payload), std::string("batch one"));
    CHECK_EQ(in[2].id, 3u);
    std::vector<mdp::received_message> in2;
    CHECK(wait_for([&] {
        rx[2]->receive(in2, 10);
        return in2.size() >= 2;
    }));
    CHECK_EQ(text(in2[1].payload), std::string("batch two"));
    CHECK_EQ(in2[1].id, 2u);
    CHECK(rx[2]->stats_snapshot().counters.messages_delivered == 2u);
    CHECK_EQ(rx[2]->stats_snapshot().gauges.delivery_queue_length, 0u);
}

// An echo through the public API: the reply goes to the id the message came from.
static void echo()
{
    mdp::context server(loopback_config());
    mdp::context client(loopback_config());
    server.start();
    client.start();
    mdp::peer_id to_server = client.connect(server.local_endpoint());

    for (int i = 0; i < 20; i++) {
        std::string body = "ping " + std::to_string(i);
        auto sent = client.send(to_server, bytes(body));
        CHECK(sent.status == mdp::send_status::ok);
        std::vector<mdp::received_message> in;
        CHECK_EQ(server.receive(in, 1, 5s), 1u);
        if (in.empty()) {
            return;
        }
        CHECK_EQ(in[0].id, sent.id);
        CHECK(server.send(in[0].peer, in[0].payload.cspan()).status == mdp::send_status::ok);
        std::vector<mdp::received_message> back;
        CHECK_EQ(client.receive(back, 1, 5s), 1u);
        if (back.empty()) {
            return;
        }
        CHECK_EQ(back[0].peer, to_server);
        CHECK_EQ(text(back[0].payload), body);
    }
}

// Several threads send to one peer at once: ids are unique and consecutive.
static void concurrent_senders()
{
    mdp::context tx(loopback_config());
    mdp::context rx(loopback_config());
    rx.start();
    tx.start();
    mdp::peer_id p = tx.connect(rx.local_endpoint());
    constexpr int T = 4, K = 500;
    std::vector<std::vector<mdp::msg_id>> got(T);
    std::vector<std::thread> threads;
    for (int t = 0; t < T; t++) {
        threads.emplace_back([&, t] {
            for (int i = 0; i < K; i++) {
                auto r = tx.send(p, bytes("m"));
                CHECK(r.status == mdp::send_status::ok);
                got[t].push_back(r.id);
            }
            std::vector<mdp::event> ev;
            tx.poll_events(ev, 10);
        });
    }
    for (auto& t : threads) {
        t.join();
    }
    std::set<mdp::msg_id> all;
    for (auto& v : got) {
        all.insert(v.begin(), v.end());
    }
    CHECK_EQ(all.size(), size_t(T * K));
    CHECK_EQ(*all.begin(), 1u);
    CHECK_EQ(*all.rbegin(), mdp::msg_id(T * K));
}

int main()
{
    peers_and_pinning();
    names_of_states_and_records();
    peers_in_id_order();
    blacklisting();
    addresses_that_are_not_ipv4();
    durations_of_ages();
    send_errors_and_limits();
    one_message_to_many();
    echo();
    concurrent_senders();
    return CHECK_RESULT();
}
