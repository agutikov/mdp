// A peer that starts again on the same address is recognised as a new run: its
// ids are not dropped as stale, it is never told that the old run's messages
// were its own, and what was pending toward the old run ends as peer_restarted.
//
// Loopback scenarios with two real instances (the same address used by two runs
// one after the other), the explicit reset, hello lost and delayed through the
// packet filter, and the receiving rules driven datagram by datagram by a raw
// socket that plays the peer.
#include "check.h"

#include "mdp/context.h"
#include "raw_packets.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <map>
#include <mutex>
#include <set>
#include <string>
#include <sys/socket.h>
#include <thread>
#include <vector>

using namespace std::chrono_literals;
using mdp::wire::incarnation_pid_bits;

namespace {

uint16_t free_port()
{
    mdp::config c;
    c.listen = mdp::resolve("127.0.0.1", "0");
    mdp::context probe(c);
    return probe.local_endpoint().port();
}

mdp::config config_on(uint16_t port, const char* extra = "", const char* retransmission_timeout = "20ms")
{
    mdp::config cfg =
        mdp::config::from_string(std::string("memory_limit=128M\nmax_peers=4\npacket_retransmission_timeout=") +
                                 retransmission_timeout + "\npeer_heartbeat_delay=20ms\nlog_level=error\n" + extra);
    cfg.listen = mdp::resolve("127.0.0.1", std::to_string(port));
    return cfg;
}

template<class F>
bool wait_for(F pred, std::chrono::milliseconds limit = 20s)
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

// Waits until `count()` reaches `target`; the time allowed is for progress, not for the whole: it starts again
// whenever the count grows, so a slow build (sanitizers) takes longer but a stuck run still ends the wait.
template<class C>
bool wait_for_count(C count, size_t target, std::chrono::milliseconds idle = 20s)
{
    size_t seen = count();
    auto last_progress = std::chrono::steady_clock::now();
    while (seen < target) {
        if (std::chrono::steady_clock::now() - last_progress > idle) {
            return false;
        }
        std::this_thread::sleep_for(2ms);
        const size_t now = count();
        if (now > seen) {
            last_progress = std::chrono::steady_clock::now();
        }
        seen = now;
    }
    return true;
}

std::span<const std::byte> bytes(const std::string& s)
{
    return std::as_bytes(std::span<const char>(s));
}

std::string text(const mdp::buffer& b)
{
    return std::string(reinterpret_cast<const char*>(b.data()), b.size());
}

// Takes the messages of an instance as they arrive, as text, in order. A sender's `delivered` says that the receiving
// library holds a message, not that the collector has it yet: a count is waited for before it is compared.
class collector
{
public:
    explicit collector(mdp::context& c) : c_(c), t_([this] { run(); }) {}
    ~collector()
    {
        stop_ = true;
        t_.join();
    }
    std::vector<std::string> all() const
    {
        std::lock_guard<std::mutex> l(m_);
        return got_;
    }
    size_t count_with(const std::string& prefix) const
    {
        std::lock_guard<std::mutex> l(m_);
        return static_cast<size_t>(std::count_if(
            got_.begin(), got_.end(), [&](const std::string& s) { return s.compare(0, prefix.size(), prefix) == 0; }));
    }
    std::set<std::string> distinct_with(const std::string& prefix) const
    {
        std::lock_guard<std::mutex> l(m_);
        std::set<std::string> r;
        for (const auto& s : got_) {
            if (s.compare(0, prefix.size(), prefix) == 0) {
                r.insert(s);
            }
        }
        return r;
    }

private:
    void run()
    {
        std::vector<mdp::received_message> in;
        while (!stop_) {
            in.clear();
            c_.receive(in, 256, 5ms);
            std::lock_guard<std::mutex> l(m_);
            for (auto& m : in) {
                got_.push_back(text(m.payload));
            }
        }
    }
    mdp::context& c_;
    std::atomic<bool> stop_{ false };
    mutable std::mutex m_;
    std::vector<std::string> got_;
    std::thread t_;
};

// Sends "<tag>:<n>" for n in 1..count, waiting out a full queue; returns id -> text.
std::map<mdp::msg_id, std::string> send_all(mdp::context& c, mdp::peer_id peer, const std::string& tag, int count)
{
    std::map<mdp::msg_id, std::string> sent;
    for (int n = 1; n <= count; n++) {
        std::string s = tag + ":" + std::to_string(n);
        for (;;) {
            auto r = c.send(peer, bytes(s));
            if (r.status == mdp::send_status::ok) {
                sent[r.id] = s;
                break;
            }
            CHECK(r.status == mdp::send_status::queue_full);
            std::this_thread::sleep_for(1ms);
        }
    }
    return sent;
}

size_t with_state(mdp::context& c, mdp::peer_id peer, const std::map<mdp::msg_id, std::string>& sent, mdp::message_status st)
{
    size_t n = 0;
    for (const auto& [id, s] : sent) {
        n += c.message_state(peer, id) == st;
    }
    return n;
}

// Waits until the instance has processed what the kernel had queued for it (nothing arrived for a while).
void settle(mdp::context& c)
{
    uint64_t last = 0;
    for (int quiet = 0; quiet < 15;) {
        uint64_t now = c.stats_snapshot().counters.rx_packets;
        quiet = now == last ? quiet + 1 : 0;
        last = now;
        std::this_thread::sleep_for(10ms);
    }
}

// A counter of the callback and the events of an instance.
struct watcher
{
    std::atomic<int> restarts{ 0 };
    mdp::peer_id last_peer = 0;
    void hook(mdp::config& cfg)
    {
        cfg.on_peer_restarted = [this](mdp::peer_id p, const mdp::endpoint&) {
            last_peer = p;
            restarts++;
        };
    }
};

// ---- the owner's scenarios: a second run of a sender on the same address -------------

struct run_result
{
    std::set<std::string> delivered_b;
    size_t delivered_b_count = 0;
    size_t b_confirmed = 0;
    uint64_t stale_dropped = 0;      // during B's run
    uint64_t duplicates_dropped = 0; // during B's run
    uint64_t peers_restarted = 0;
    int callback_restarts = 0;
};

// A sends `count_a` messages and ends; then B, with A's address, sends `count_b`.
// `with_a` false: B is the only sender (the control). `retransmission_timeout` is that of every instance.
run_result sender_runs(bool with_a, int count_a, int count_b, const char* retransmission_timeout = "20ms")
{
    const uint16_t port_r = free_port(), port_a = free_port();
    watcher w;
    mdp::config rcfg = config_on(port_r, "", retransmission_timeout);
    w.hook(rcfg);
    mdp::context r(rcfg);
    r.start();
    collector got(r);
    const mdp::endpoint r_ep = r.local_endpoint();
    if (with_a) {
        mdp::context a(config_on(port_a, "", retransmission_timeout));
        a.start();
        mdp::peer_id pr = a.connect(r_ep);
        send_all(a, pr, "A", count_a);
        CHECK(wait_for_count([&] { return got.count_with("A:"); }, static_cast<size_t>(count_a)));
        CHECK(a.stop(20s));
    }
    // A's datagrams still queued for r are processed before B's hello (one socket, in order): wait for them.
    settle(r);
    std::this_thread::sleep_for(5ms); // a later start has a greater incarnation
    run_result out;
    const auto before = r.stats_snapshot().counters;
    mdp::context b(config_on(port_a, "", retransmission_timeout));
    b.start();
    mdp::peer_id pr = b.connect(r_ep);
    auto sent = send_all(b, pr, "B", count_b);
    CHECK(wait_for_count([&] { return got.count_with("B:"); }, static_cast<size_t>(count_b)));
    CHECK(wait_for_count([&] { return with_state(b, pr, sent, mdp::message_status::delivered); }, sent.size()));
    std::this_thread::sleep_for(100ms); // anything wrong would show now: duplicates, stale drops
    out.delivered_b = got.distinct_with("B:");
    out.delivered_b_count = got.count_with("B:");
    auto bs = b.stats_snapshot().counters;
    out.b_confirmed = bs.messages_confirmed;
    auto rs = r.stats_snapshot().counters;
    out.stale_dropped = rs.stale_dropped - before.stale_dropped;
    out.duplicates_dropped = rs.duplicates_dropped - before.duplicates_dropped;
    out.peers_restarted = rs.peers_restarted;
    out.callback_restarts = w.restarts;
    return out;
}

// Nothing is lost on loopback, so the retransmission timeout is long: a slow build (sanitizers) must not make the
// sender give up messages the receiver already has, or send again what only waits in a queue.
constexpr const char* slow_timeout = "2s";

void second_run_of_a_sender()
{
    // A short second run after a long one: what B reports is exactly what was delivered.
    auto after_a = sender_runs(true, 3000, 10, slow_timeout);
    CHECK_EQ(after_a.delivered_b_count, 10u);
    CHECK_EQ(after_a.delivered_b.size(), 10u);
    CHECK_EQ(after_a.b_confirmed, 10u);
    CHECK_EQ(after_a.stale_dropped, 0u);
    CHECK_EQ(after_a.duplicates_dropped, 0u);
    CHECK_EQ(after_a.peers_restarted, 1u);
    CHECK_EQ(after_a.callback_restarts, 1);

    // Invariance: what is delivered of B's messages is the same with and without the first run.
    auto alone = sender_runs(false, 0, 10, slow_timeout);
    CHECK(alone.delivered_b == after_a.delivered_b);
    CHECK_EQ(alone.peers_restarted, 0u);
    CHECK_EQ(alone.b_confirmed, after_a.b_confirmed);
    CHECK_EQ(alone.delivered_b_count, after_a.delivered_b_count);
}

void second_run_at_full_rate()
{
    // More messages than the window of the sender (4096 unconfirmed): the second run works at once.
    auto r = sender_runs(true, 6000, 12000, slow_timeout);
    CHECK_EQ(r.delivered_b_count, 12000u);
    CHECK_EQ(r.delivered_b.size(), 12000u);
    CHECK_EQ(r.b_confirmed, 12000u);
    // (at this rate late retransmissions of settled messages are dropped as stale or duplicate, never delivered twice)
    CHECK_EQ(r.peers_restarted, 1u);
}

// ---- the receiver starts again instead -----------------------------------------------

void receiver_restart()
{
    const uint16_t port_r = free_port(), port_a = free_port();
    watcher w;
    mdp::config acfg = config_on(port_a);
    w.hook(acfg);
    mdp::context a(acfg);
    a.start();
    std::map<mdp::msg_id, std::string> sent;
    std::set<std::string> delivered_somewhere;
    mdp::peer_id pr = 0;
    {
        mdp::context r1(config_on(port_r));
        r1.start();
        collector got1(r1);
        pr = a.connect(r1.local_endpoint());
        sent = send_all(a, pr, "A1", 100);
        CHECK(wait_for([&] { return with_state(a, pr, sent, mdp::message_status::delivered) == sent.size(); }));
        for (auto& s : got1.distinct_with("A1:")) {
            delivered_somewhere.insert(s);
        }
        CHECK(wait_for_count([&] { return got1.count_with("A1:"); }, 100));
        CHECK_EQ(got1.count_with("A1:"), 100u);
        CHECK(r1.stop(5s));
    }
    std::this_thread::sleep_for(5ms);
    mdp::context r2(config_on(port_r));
    r2.start();
    collector got2(r2);
    // sent at once: A still takes the new instance for the old one
    auto second = send_all(a, pr, "A2", 100);
    // sent when A knows the new run
    CHECK(wait_for([&] { return w.restarts == 1; }));
    auto third = send_all(a, pr, "A3", 100);
    CHECK(wait_for([&] { return with_state(a, pr, third, mdp::message_status::delivered) == third.size(); }));
    CHECK(wait_for_count([&] { return got2.count_with("A3:"); }, 100));
    CHECK_EQ(got2.count_with("A3:"), 100u);
    CHECK_EQ(got2.distinct_with("A3:").size(), 100u);
    // no message is delivered twice, and A claims nothing r2 did not deliver
    std::this_thread::sleep_for(100ms);
    auto all2 = got2.all();
    std::set<std::string> distinct2(all2.begin(), all2.end());
    CHECK_EQ(distinct2.size(), all2.size());
    for (auto& [id, s] : second) {
        auto st = a.message_state(pr, id);
        // (r1 announced that it was closing: a message queued before A saw the new run is refused, never sent)
        CHECK(st == mdp::message_status::peer_restarted || st == mdp::message_status::delivered ||
              st == mdp::message_status::refused_by_peer);
        if (st == mdp::message_status::delivered) {
            CHECK(distinct2.count(s) == 1);
        }
    }
    CHECK_EQ(a.stats_snapshot().counters.peers_restarted, 1u);
    CHECK_EQ(a.stats_snapshot().counters.messages_peer_restarted,
             with_state(a, pr, second, mdp::message_status::peer_restarted));
    CHECK_EQ(a.stats_snapshot().counters.window_anomalies, 0u);
}

// ---- restart while messages are pending in both directions ---------------------------

// A filter that drops the data datagrams an instance gets while `mute` is set.
void mute_data(mdp::config& cfg, std::atomic<bool>& mute)
{
    cfg.filter = [&mute](mdp::filter_direction dir, const mdp::endpoint&, std::span<const std::byte> datagram) {
        mdp::filter_verdict v;
        v.drop = dir == mdp::filter_direction::rx && mute.load() && !datagram.empty() &&
                 (static_cast<uint8_t>(datagram[0]) & 0x80) == 0;
        return v;
    };
}

void restart_with_pending_both_ways()
{
    const uint16_t port_r = free_port(), port_a = free_port();
    std::atomic<bool> mute_r{ true }, mute_a{ true };
    watcher wr;
    mdp::config rcfg = config_on(port_r);
    mute_data(rcfg, mute_r);
    wr.hook(rcfg);
    mdp::context r(rcfg);
    r.start();
    collector got_r(r);
    std::map<mdp::msg_id, std::string> r_sent;
    mdp::peer_id r_to_a = 0;
    {
        mdp::config acfg = config_on(port_a);
        mute_data(acfg, mute_a);
        mdp::context a(acfg);
        a.start();
        mdp::peer_id a_to_r = a.connect(r.local_endpoint());
        r_to_a = r.connect(a.local_endpoint());
        auto a_sent = send_all(a, a_to_r, "A", 20);
        r_sent = send_all(r, r_to_a, "R", 20);
        // both sides hold unconfirmed messages: the data is retransmitted and dropped at the other end
        CHECK(wait_for([&] { return with_state(a, a_to_r, a_sent, mdp::message_status::sent) == 20; }));
        CHECK(wait_for([&] { return with_state(r, r_to_a, r_sent, mdp::message_status::sent) == 20; }));
        CHECK(wait_for([&] { return a.stats_snapshot().counters.retransmissions_data > 20; }));
        a.stop();
    }
    std::this_thread::sleep_for(5ms);
    mdp::config acfg = config_on(port_a);
    mdp::context a2(acfg);
    a2.start();
    collector got_a2(a2);
    mdp::peer_id a2_to_r = a2.connect(r.local_endpoint());
    // R recognises the new run: what it had pending ends, the callback is called
    CHECK(wait_for([&] { return wr.restarts == 1; }));
    CHECK_EQ(with_state(r, r_to_a, r_sent, mdp::message_status::peer_restarted), 20u);
    CHECK_EQ(r.stats_snapshot().counters.messages_peer_restarted, 20u);
    CHECK_EQ(r.stats_snapshot().counters.messages_timed_out, 0u);
    // the old run's messages that R still held are not delivered to the new run, nor to R's application
    mute_r = false;
    auto fresh = send_all(a2, a2_to_r, "A2", 30);
    CHECK(wait_for([&] { return with_state(a2, a2_to_r, fresh, mdp::message_status::delivered) == 30; }));
    CHECK(wait_for_count([&] { return got_r.count_with("A2:"); }, 30));
    CHECK_EQ(got_r.count_with("A2:"), 30u);
    CHECK_EQ(got_r.distinct_with("A2:").size(), 30u);
    // ids continue at R toward the same address: its next message is id 21 and arrives
    auto next = send_all(r, r_to_a, "R2", 5);
    CHECK_EQ(next.begin()->first, 21u);
    CHECK(wait_for([&] { return with_state(r, r_to_a, next, mdp::message_status::delivered) == 5; }));
    CHECK(wait_for_count([&] { return got_a2.count_with("R2:"); }, 5));
    CHECK_EQ(got_a2.distinct_with("R2:").size(), 5u);
    CHECK_EQ(got_a2.count_with("R:"), 0u); // none of the 20 that ended
}

// ---- hello lost, hello delayed ---------------------------------------------------------

struct hello_filter
{
    std::atomic<int> drop_service{ 0 };      // service datagrams still to drop on the way out
    std::chrono::microseconds delay{ 0 };    // added to service datagrams on the way out
    std::atomic<bool> heard{ false };        // a datagram arrived from the peer
    std::atomic<int> data_before_heard{ 0 }; // data sent before it did
};

void hello_trouble(int drops, std::chrono::microseconds delay)
{
    const uint16_t port_r = free_port(), port_b = free_port();
    watcher w;
    mdp::config rcfg = config_on(port_r);
    w.hook(rcfg);
    mdp::context r(rcfg);
    r.start();
    collector got(r);
    {
        mdp::context a(config_on(port_b));
        a.start();
        send_all(a, a.connect(r.local_endpoint()), "A", 50);
        CHECK(wait_for([&] { return got.count_with("A:") == 50; }));
        CHECK(a.stop(10s));
    }
    std::this_thread::sleep_for(5ms);
    hello_filter hf;
    hf.drop_service = drops;
    hf.delay = delay;
    mdp::config bcfg = config_on(port_b);
    bcfg.filter = [&hf](mdp::filter_direction dir, const mdp::endpoint&, std::span<const std::byte> datagram) {
        mdp::filter_verdict v;
        if (datagram.empty()) {
            return v;
        }
        const bool service = (static_cast<uint8_t>(datagram[0]) & 0x80) != 0;
        if (dir == mdp::filter_direction::rx) {
            hf.heard = true;
        } else if (service) {
            if (hf.drop_service.load() > 0) {
                hf.drop_service--;
                v.drop = true;
            }
            v.delay = hf.delay;
        } else if (!hf.heard) {
            hf.data_before_heard++;
        }
        return v;
    };
    mdp::context b(bcfg);
    b.start();
    mdp::peer_id pr = b.connect(r.local_endpoint());
    auto sent = send_all(b, pr, "B", 10);
    CHECK(wait_for([&] { return with_state(b, pr, sent, mdp::message_status::delivered) == 10; }));
    std::this_thread::sleep_for(100ms);
    // nothing was put on the wire before the peer had answered, so nothing was dropped as stale or doubled
    CHECK_EQ(hf.data_before_heard.load(), 0);
    CHECK(wait_for_count([&] { return got.count_with("B:"); }, 10));
    CHECK_EQ(got.count_with("B:"), 10u);
    CHECK_EQ(got.distinct_with("B:").size(), 10u);
    auto rs = r.stats_snapshot().counters;
    CHECK_EQ(rs.stale_dropped, 0u);
    CHECK_EQ(rs.duplicates_dropped, 0u);
    CHECK_EQ(rs.peers_restarted, 1u);
    CHECK_EQ(w.restarts, 1);
}

void hello_lost_and_delayed()
{
    hello_trouble(0, 0us);
    hello_trouble(4, 0us);  // the first hellos are lost: the next one is sent after another heartbeat delay
    hello_trouble(0, 60ms); // every service datagram is late: the data waits for the answer
    hello_trouble(3, 40ms);
}

// ---- the explicit reset -----------------------------------------------------------------

void explicit_reset()
{
    const uint16_t port_a = free_port(), port_b = free_port();
    std::atomic<bool> mute_b{ false };
    watcher wa, wb;
    mdp::config acfg = config_on(port_a);
    wa.hook(acfg);
    mdp::config bcfg = config_on(port_b);
    mute_data(bcfg, mute_b);
    wb.hook(bcfg);
    mdp::context a(acfg), b(bcfg);
    a.start();
    b.start();
    collector got_a(a), got_b(b);
    mdp::peer_id ab = a.connect(b.local_endpoint());
    mdp::peer_id ba = b.connect(a.local_endpoint());
    CHECK(!a.reset_peer(mdp::resolve("127.0.0.1", "9"))); // no such peer
    auto first = send_all(a, ab, "A1", 20);
    CHECK(wait_for([&] { return with_state(a, ab, first, mdp::message_status::delivered) == 20; }));
    // 5 messages are pending when A resets the pair
    mute_b = true;
    auto pending = send_all(a, ab, "A2", 5);
    CHECK(wait_for([&] { return with_state(a, ab, pending, mdp::message_status::sent) == 5; }));
    const auto before = a.incarnation();
    CHECK(a.reset_peer(b.local_endpoint()));
    CHECK_EQ(with_state(a, ab, pending, mdp::message_status::peer_restarted), 5u);
    CHECK_EQ(wa.restarts, 1);
    CHECK(wait_for([&] { return wb.restarts == 1; }));
    CHECK_EQ(a.incarnation(), before); // the instance keeps its own; the pair got a greater one
    std::this_thread::sleep_for(100ms);
    mute_b = false;
    auto after = send_all(a, ab, "A3", 20);
    CHECK_EQ(after.begin()->first, 26u); // ids continue
    CHECK(wait_for([&] { return with_state(a, ab, after, mdp::message_status::delivered) == 20; }));
    CHECK(wait_for_count([&] { return got_b.count_with("A3:"); }, 20));
    CHECK_EQ(got_b.count_with("A3:"), 20u);
    CHECK_EQ(got_b.distinct_with("A3:").size(), 20u);
    CHECK_EQ(got_b.count_with("A2:"), 0u); // nobody takes the ended messages
    // and the other direction works after it
    auto back = send_all(b, ba, "B1", 10);
    CHECK(wait_for([&] { return with_state(b, ba, back, mdp::message_status::delivered) == 10; }));
    CHECK(wait_for_count([&] { return got_a.count_with("B1:"); }, 10));
    CHECK_EQ(got_a.distinct_with("B1:").size(), 10u);
    CHECK_EQ(b.stats_snapshot().counters.peers_restarted, 1u);
    CHECK_EQ(a.stats_snapshot().counters.peers_restarted, 0u);
}

// ---- the receiving rules, datagram by datagram ------------------------------------------

// What a raw peer reads from the instance under test.
struct raw_peer
{
    raw::socket_to sock;
    mdp::buffer last; // what the parsed views of the last read point into
    explicit raw_peer(const mdp::endpoint& to) : sock(to)
    {
        timeval tv{ 0, 20000 };
        setsockopt(sock.fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
    }
    void send(const mdp::buffer& b) { sock.send(b.cspan()); }
    // The next datagram within `limit`, parsed (cls malformed when none).
    mdp::wire::parsed next(std::chrono::milliseconds limit)
    {
        auto end = std::chrono::steady_clock::now() + limit;
        last = mdp::buffer(2000);
        while (std::chrono::steady_clock::now() < end) {
            ssize_t n = recv(sock.fd, last.data(), last.size(), 0);
            if (n > 0) {
                return mdp::wire::parse(last.cspan().first(static_cast<size_t>(n)), false, false, 1024);
            }
        }
        return mdp::wire::parsed{};
    }
    // Reads until a datagram satisfying `pred` or the time is up.
    template<class P>
    bool wait(P pred, std::chrono::milliseconds limit, mdp::wire::parsed* found = nullptr)
    {
        auto end = std::chrono::steady_clock::now() + limit;
        while (std::chrono::steady_clock::now() < end) {
            auto p = next(20ms);
            if (p.cls != mdp::wire::pkt_class::malformed && pred(p)) {
                if (found) {
                    *found = p; // valid until the next read
                }
                return true;
            }
        }
        return false;
    }
};

bool is_data(const mdp::wire::parsed& p)
{
    return p.cls == mdp::wire::pkt_class::data;
}

void receiving_rules()
{
    using raw::confirmation;
    using raw::received;
    namespace w = mdp::wire;
    const uint64_t inc = raw::peer_incarnation;
    const uint64_t newer = inc + (uint64_t{ 1 } << incarnation_pid_bits);
    watcher wy;
    mdp::config cfg = config_on(free_port());
    wy.hook(cfg);
    mdp::context y(cfg);
    y.start();
    const uint64_t yi = y.incarnation();
    raw_peer p(y.local_endpoint());
    auto counters = [&] { return y.stats_snapshot().counters; };

    // an unknown address announces itself: adopted, nothing restarts; the answer names its run
    p.send(confirmation(0, {}, 0, inc));
    w::parsed seen;
    CHECK(p.wait([&](const w::parsed& x) { return x.cls == w::pkt_class::heartbeat && x.answers() == inc; }, 2s, &seen));
    CHECK_EQ(seen.incarnation(), yi);
    CHECK_EQ(counters().peers_restarted, 0u);
    CHECK_EQ(y.peer_count(), 1u);
    mdp::peer_id py = y.peers()[0].id;

    // a message waits until the peer has answered the instance's incarnation
    mdp::buffer m1 = raw::filled(10, 1);
    auto r1 = y.send(py, m1.cspan());
    CHECK(r1.status == mdp::send_status::ok && r1.id == 1);
    CHECK(!p.wait(is_data, 150ms));
    CHECK(y.message_state(py, 1) == mdp::message_status::queued);
    p.send(confirmation(0, {}, yi, inc));
    w::parsed data;
    CHECK(p.wait(is_data, 2s, &data));
    CHECK_EQ(data.h.id, 1u);
    CHECK(y.message_state(py, 1) == mdp::message_status::sent);

    // entries answering another run of the instance, or none, are not believed
    p.send(confirmation(0, { received(1) }, yi + (uint64_t{ 1 } << incarnation_pid_bits), inc));
    std::this_thread::sleep_for(100ms);
    CHECK(y.message_state(py, 1) == mdp::message_status::sent);
    CHECK_EQ(counters().stale_incarnation, 1u);
    p.send(confirmation(0, { received(1) }, 0, inc));
    std::this_thread::sleep_for(100ms);
    CHECK(y.message_state(py, 1) == mdp::message_status::sent);
    CHECK_EQ(counters().stale_incarnation, 1u); // a hello, not a stale datagram
    // a confirmation of an older run of the peer is dropped whole, even if it answers this run
    p.send(confirmation(0, { received(1) }, yi, inc - 1));
    std::this_thread::sleep_for(100ms);
    CHECK(y.message_state(py, 1) == mdp::message_status::sent);
    CHECK_EQ(counters().stale_incarnation, 2u);
    CHECK_EQ(counters().peers_restarted, 0u);
    // the same incarnation, repeated, changes nothing but is believed
    p.send(confirmation(0, { received(1) }, yi, inc));
    CHECK(wait_for([&] { return y.message_state(py, 1) == mdp::message_status::delivered; }, 2s));
    p.send(confirmation(0, { received(1) }, yi, inc));
    std::this_thread::sleep_for(50ms);
    CHECK_EQ(counters().peers_restarted, 0u);
    CHECK_EQ(counters().stale_incarnation, 2u);

    // data of the old run: ids 1, 2 are taken, a repeated one is a duplicate
    mdp::buffer pay = raw::filled(20, 9);
    p.send(raw::datagram(0, 1, pay.cspan()));
    p.send(raw::datagram(0, 2, pay.cspan()));
    p.send(raw::datagram(0, 2, pay.cspan()));
    CHECK(wait_for([&] { return counters().duplicates_dropped == 1; }, 2s));
    std::vector<mdp::received_message> in;
    CHECK_EQ(y.receive(in, 10, 1s), 2u);

    // a message pending when the peer starts a new run ends, nothing of the old run is kept
    auto r2 = y.send(py, m1.cspan());
    CHECK_EQ(r2.id, 2u);
    CHECK(p.wait([](const w::parsed& x) { return is_data(x) && x.h.id == 2; }, 2s));
    p.send(confirmation(0, {}, 0, newer)); // its new run knows no incarnation of ours yet
    CHECK(wait_for([&] { return wy.restarts == 1; }, 2s));
    CHECK(y.message_state(py, 2) == mdp::message_status::peer_restarted);
    CHECK_EQ(counters().peers_restarted, 1u);
    CHECK_EQ(counters().messages_peer_restarted, 1u);
    CHECK_EQ(y.peer_count(), 1u); // the record and its id stay
    CHECK(y.peers()[0].id == py);
    std::vector<mdp::event> ev;
    y.poll_events(ev, 100);
    CHECK(std::count_if(ev.begin(), ev.end(), [](const mdp::event& e) {
              return e.type == mdp::event_type::peer_restarted && e.id == 2;
          }) == 1);
    // the new run's ids start again: id 1 is taken, not dropped as stale
    p.send(raw::datagram(0, 1, pay.cspan()));
    in.clear();
    CHECK_EQ(y.receive(in, 10, 1s), 1u);
    CHECK_EQ(counters().stale_dropped, 0u);
    // and the message sent now waits for the new run's answer; ids continue
    auto r3 = y.send(py, m1.cspan());
    CHECK_EQ(r3.id, 3u);
    CHECK(!p.wait(is_data, 150ms));
    p.send(confirmation(0, {}, yi, newer));
    CHECK(p.wait([](const w::parsed& x) { return is_data(x) && x.h.id == 3; }, 2s));
    // a late datagram of the old run (its hello, say) is ignored
    p.send(confirmation(0, {}, yi, inc));
    std::this_thread::sleep_for(100ms);
    CHECK_EQ(counters().peers_restarted, 1u);
    CHECK_EQ(counters().stale_incarnation, 3u);
    CHECK(y.message_state(py, 3) == mdp::message_status::sent);
}

} // namespace

// receive() sends nothing: the entries a peer sees for a message are those of its one confirmation, whether or not the
// application has taken the message. The waits of the confirmation are 40, 80, 160 and 320 ms from the first entry.
static size_t entries_seen_for_one_message(bool application_takes)
{
    namespace w = mdp::wire;
    const uint64_t inc = raw::peer_incarnation;
    mdp::config cfg = config_on(free_port(), "retransmission_retry_limit=7\n");
    mdp::context y(cfg);
    y.start();
    const uint64_t yi = y.incarnation();
    raw_peer p(y.local_endpoint());
    p.send(raw::confirmation(0, {}, 0, inc));
    CHECK(p.wait([&](const w::parsed& x) { return x.cls == w::pkt_class::heartbeat && x.answers() == inc; }, 2s));
    p.send(raw::confirmation(0, {}, yi, inc));
    mdp::buffer pay = raw::filled(20, 3);
    p.send(raw::datagram(0, 1, pay.cspan()));
    size_t sends = 0;
    bool other = false;
    const auto count = [&](const w::parsed& x) {
        if (x.cls == w::pkt_class::confirmation) {
            x.for_each_word_entry([&](const w::entry_view& e) {
                sends += e.type == w::entry_received && e.id == 1 ? 1 : 0;
                other = other || e.type != w::entry_received || e.id != 1;
            });
        }
        return false;
    };
    std::vector<mdp::received_message> in;
    if (application_takes) {
        CHECK_EQ(y.receive(in, 10, 10s), 1u);
    }
    p.wait(count, 450ms);
    CHECK(!other);
    return sends;
}

static void receive_sends_nothing()
{
    const size_t without = entries_seen_for_one_message(false);
    const size_t with = entries_seen_for_one_message(true);
    CHECK(without >= 2u);
    CHECK(with >= 2u);
    CHECK(with <= without + 1);
}

int main()
{
    receive_sends_nothing();
    receiving_rules();
    second_run_of_a_sender();
    second_run_at_full_rate();
    receiver_restart();
    restart_with_pending_both_ways();
    hello_lost_and_delayed();
    explicit_reset();
    return CHECK_RESULT();
}
