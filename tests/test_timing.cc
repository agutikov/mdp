// Timing in the library: the latency histograms and the message trace of a loopback pair of
// instances, and the concurrent histogram under writers and readers (meant for the thread
// sanitizer too). The identities hold exactly once both instances have stopped.
#include "check.h"

#include "mdp/batch.h"
#include "mdp/context.h"
#include "mdp/histogram.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <random>
#include <set>
#include <thread>
#include <vector>

using namespace std::chrono_literals;

static mdp::config base_config(bool timing, size_t trace)
{
    mdp::config cfg;
    cfg.listen = mdp::resolve("127.0.0.1", "0");
    cfg.log.level = spdlog::level::warn;
    cfg.latency_histograms = timing;
    cfg.message_trace_capacity = trace;
    return cfg;
}

// Sends `n` messages of `size` bytes from `a` to `b`; returns when b's application has them all and
// a's application has seen every received_by_peer event.
static void send_all(mdp::context& a, mdp::context& b, int n, size_t size)
{
    mdp::buffer payload(size);
    std::fill(payload.span().begin(), payload.span().end(), std::byte{ 0x5A });
    const mdp::peer_id to = a.connect(b.local_endpoint());
    int sent = 0, received = 0, confirmed = 0;
    std::vector<mdp::received_message> got;
    std::vector<mdp::event> events;
    auto end = std::chrono::steady_clock::now() + 30s;
    while ((received < n || confirmed < n) && std::chrono::steady_clock::now() < end) {
        if (sent < n && a.send(to, payload.cspan()).status == mdp::send_status::ok) {
            sent++;
        }
        got.clear();
        received += static_cast<int>(b.receive(got, 256, 0ms));
        events.clear();
        a.poll_events(events, 256, 0ms);
        for (const auto& e : events) {
            confirmed += e.type == mdp::event_type::delivered;
        }
        if (sent == n) {
            std::this_thread::sleep_for(1ms);
        }
    }
    CHECK_EQ(received, n);
    CHECK_EQ(confirmed, n);
}

static void ordered(const mdp::latency_summary& s, const char* what)
{
    const bool ok = s.p50_ns <= s.p95_ns && s.p95_ns <= s.p99_ns && s.p99_ns <= s.p999_ns && s.p999_ns <= s.max_ns &&
                    (s.count == 0 || s.sum_ns >= s.max_ns) && (s.count > 0 || s.sum_ns == 0);
    if (!ok) {
        std::fprintf(stderr,
                     "%s: percentiles %llu %llu %llu %llu max %llu\n",
                     what,
                     (unsigned long long)s.p50_ns,
                     (unsigned long long)s.p95_ns,
                     (unsigned long long)s.p99_ns,
                     (unsigned long long)s.p999_ns,
                     (unsigned long long)s.max_ns);
    }
    CHECK(ok);
}

static bool same(const mdp::latency_summary& x, const mdp::latency_summary& y)
{
    return x.count == y.count && x.sum_ns == y.sum_ns && x.p50_ns == y.p50_ns && x.p95_ns == y.p95_ns && x.p99_ns == y.p99_ns &&
           x.p999_ns == y.p999_ns && x.max_ns == y.max_ns;
}

static bool zero(const mdp::latency_summary& s)
{
    return s.count == 0 && s.sum_ns == 0 && s.p50_ns == 0 && s.p95_ns == 0 && s.p99_ns == 0 && s.p999_ns == 0 && s.max_ns == 0;
}

// One direction of traffic, histograms and trace on: the identities of the summaries and the records.
static void identities()
{
    constexpr int N = 500;
    constexpr size_t ring = 64;
    mdp::context a(base_config(true, ring)), b(base_config(true, ring));
    a.start();
    b.start();
    send_all(a, b, N, 100);
    a.stop();
    b.stop();
    const mdp::stats sa = a.stats_snapshot(), sb = b.stats_snapshot();

    // The sender: one sample per message the peer confirmed (the second, delivered confirmation is not timed).
    CHECK(sa.latency_histograms);
    CHECK_EQ(sa.counters.messages_confirmed, static_cast<uint64_t>(N));
    CHECK_EQ(sa.latency.confirm.count, static_cast<uint64_t>(N));
    CHECK_EQ(sa.latency.queue_wait.count, static_cast<uint64_t>(N));
    CHECK_EQ(sa.latency.network.count, static_cast<uint64_t>(N));
    CHECK_EQ(sa.latency.confirm.sum_ns, sa.latency.queue_wait.sum_ns + sa.latency.network.sum_ns);
    CHECK(sa.latency.confirm.max_ns >= sa.latency.queue_wait.max_ns);
    CHECK(sa.latency.confirm.max_ns >= sa.latency.network.max_ns);
    CHECK(sa.latency.confirm.sum_ns > 0);
    CHECK(zero(sa.latency.receive_wait));
    CHECK_EQ(sa.peers.size(), 1u);
    CHECK(same(sa.peers[0].latency.confirm, sa.latency.confirm));
    CHECK(same(sa.peers[0].latency.queue_wait, sa.latency.queue_wait));
    CHECK(same(sa.peers[0].latency.network, sa.latency.network));
    ordered(sa.latency.confirm, "confirm");
    ordered(sa.latency.queue_wait, "queue_wait");
    ordered(sa.latency.network, "network");

    // The receiver: one sample per message receive() returned.
    CHECK(sb.latency_histograms);
    CHECK_EQ(sb.counters.messages_delivered, static_cast<uint64_t>(N));
    CHECK_EQ(sb.latency.receive_wait.count, static_cast<uint64_t>(N));
    CHECK(zero(sb.latency.confirm) && zero(sb.latency.queue_wait) && zero(sb.latency.network));
    CHECK_EQ(sb.peers.size(), 1u);
    CHECK(same(sb.peers[0].latency.receive_wait, sb.latency.receive_wait));
    ordered(sb.latency.receive_wait, "receive_wait");

    // The trace: the last `ring` records, the others counted as overwritten.
    CHECK_EQ(sa.trace.capacity, ring);
    CHECK_EQ(sa.trace.records, static_cast<uint64_t>(N));
    CHECK_EQ(sa.trace.overwritten, static_cast<uint64_t>(N) - ring);
    std::vector<mdp::message_record> rec;
    CHECK_EQ(a.message_trace(rec), ring);
    CHECK_EQ(rec.size(), ring);
    std::set<uint64_t> ids;
    int64_t last_end = 0;
    for (const auto& r : rec) {
        CHECK(r.kind == mdp::record_kind::confirmed);
        CHECK_EQ(r.size, 100u);
        CHECK(r.sent_ns > 0 && r.first_tx_ns >= r.sent_ns && r.end_ns >= r.first_tx_ns);
        CHECK(r.end_ns >= last_end); // oldest first
        last_end = r.end_ns;
        CHECK(r.id >= 1 && r.id <= static_cast<uint64_t>(N));
        ids.insert(r.id);
    }
    CHECK_EQ(ids.size(), ring);
    CHECK_EQ(sb.trace.records, static_cast<uint64_t>(N));
    std::vector<mdp::message_record> got;
    CHECK_EQ(b.message_trace(got), ring);
    for (const auto& r : got) {
        CHECK(r.kind == mdp::record_kind::received);
        CHECK(r.sent_ns > 0 && r.first_tx_ns == 0 && r.end_ns >= r.sent_ns);
        CHECK_EQ(r.size, 100u);
    }
    // Appends: a second read adds to what is there.
    CHECK_EQ(b.message_trace(got), ring);
    CHECK_EQ(got.size(), 2 * ring);
}

// Off: nothing is measured, and it says so.
static void off()
{
    mdp::context a(base_config(false, 0)), b(base_config(false, 0));
    a.start();
    b.start();
    send_all(a, b, 100, 100);
    a.stop();
    b.stop();
    for (mdp::context* c : { &a, &b }) {
        const mdp::stats s = c->stats_snapshot();
        CHECK(!s.latency_histograms);
        CHECK(zero(s.latency.queue_wait) && zero(s.latency.confirm) && zero(s.latency.network) && zero(s.latency.receive_wait));
        CHECK(s.trace.capacity == 0 && s.trace.records == 0 && s.trace.overwritten == 0);
        for (const auto& p : s.peers) {
            CHECK(zero(p.latency.confirm) && zero(p.latency.receive_wait));
        }
        std::vector<mdp::message_record> rec;
        CHECK_EQ(c->message_trace(rec), 0u);
        CHECK(rec.empty());
    }
    CHECK_EQ(a.stats_snapshot().counters.messages_confirmed, 100u);
}

// Messages arrive while the application reads the queue, with receive() and with take(): every received record still
// ends no earlier than it began.
static void arriving_while_read(bool views)
{
    constexpr int N = 20000;
    mdp::context a(base_config(true, 0)), b(base_config(true, N));
    a.start();
    b.start();
    const mdp::peer_id to = a.connect(b.local_endpoint());
    std::thread sender([&] {
        mdp::buffer payload(100);
        std::fill(payload.span().begin(), payload.span().end(), std::byte{ 0x5A });
        const auto end = std::chrono::steady_clock::now() + 30s;
        for (int sent = 0; sent < N && std::chrono::steady_clock::now() < end;) {
            sent += a.send(to, payload.cspan()).status == mdp::send_status::ok ? 1 : 0;
        }
    });
    auto taker = b.open_receiver();
    std::vector<mdp::received_message> got;
    int received = 0;
    const auto end = std::chrono::steady_clock::now() + 30s;
    while (received < N && std::chrono::steady_clock::now() < end) {
        if (views) {
            const size_t n = taker->take(N, 0ms).size();
            taker->release(n);
            received += static_cast<int>(n);
        } else {
            got.clear();
            received += static_cast<int>(b.receive(got, N, 0ms));
        }
    }
    sender.join();
    CHECK_EQ(received, N);
    std::vector<mdp::message_record> rec;
    CHECK_EQ(b.message_trace(rec), static_cast<size_t>(N));
    int backwards = 0;
    for (const auto& r : rec) {
        backwards += r.end_ns < r.sent_ns ? 1 : 0;
    }
    CHECK_EQ(backwards, 0);
    a.stop();
    b.stop();
}

// A message to a peer that never answers ends as a timeout: it is traced (never sent: no first
// transmission) and is in no histogram.
static void timed_out()
{
    std::string text =
        "packet_retransmission_timeout=5ms\nretransmission_retry_limit=2\nlatency_histograms=true\nmessage_trace_capacity=8\n";
    mdp::config cfg = mdp::config::from_string(text);
    cfg.listen = mdp::resolve("127.0.0.1", "0");
    cfg.log.level = spdlog::level::err;
    mdp::endpoint nobody;
    {
        mdp::context closed(base_config(false, 0)); // its port is free once it is gone
        nobody = closed.local_endpoint();
    }
    mdp::context a(cfg);
    a.start();
    const mdp::peer_id to = a.connect(nobody);
    mdp::buffer payload(64);
    std::fill(payload.span().begin(), payload.span().end(), std::byte{ 1 });
    for (int i = 0; i < 3; i++) {
        CHECK(a.send(to, payload.cspan()).status == mdp::send_status::ok);
    }
    int timeouts = 0;
    std::vector<mdp::event> events;
    auto end = std::chrono::steady_clock::now() + 20s;
    while (timeouts < 3 && std::chrono::steady_clock::now() < end) {
        events.clear();
        a.poll_events(events, 16, 50ms);
        for (const auto& e : events) {
            timeouts += e.type == mdp::event_type::timeout;
        }
    }
    CHECK_EQ(timeouts, 3);
    a.stop();
    const mdp::stats s = a.stats_snapshot();
    CHECK(zero(s.latency.confirm) && zero(s.latency.queue_wait) && zero(s.latency.network));
    CHECK_EQ(s.trace.records, 3u);
    std::vector<mdp::message_record> rec;
    CHECK_EQ(a.message_trace(rec), 3u);
    for (const auto& r : rec) {
        CHECK(r.kind == mdp::record_kind::timed_out);
        CHECK(r.sent_ns > 0 && r.end_ns >= r.sent_ns && r.first_tx_ns == 0);
        CHECK_EQ(r.size, 64u);
    }
}

// Writers on one concurrent histogram, and readers taking snapshots meanwhile: after the writers
// stop the snapshot is exactly what one thread recording the same samples gets.
static void concurrent_histogram_exact()
{
    constexpr int threads = 4;
    constexpr int per_thread = 100000;
    std::vector<std::vector<uint64_t>> samples(threads);
    mdp::histogram reference;
    for (int t = 0; t < threads; t++) {
        std::mt19937_64 rng(1000 + t);
        std::lognormal_distribution<double> d(10.0, 2.0);
        for (int i = 0; i < per_thread; i++) {
            samples[t].push_back(static_cast<uint64_t>(d(rng)));
            reference.record(samples[t].back());
        }
    }
    mdp::concurrent_histogram h;
    std::atomic<bool> done{ false };
    std::thread reader([&] {
        uint64_t last = 0;
        while (!done) {
            const mdp::histogram s = h.snapshot();
            CHECK(s.count() >= last); // the count of a snapshot is the sum of its buckets: never goes back
            last = s.count();
            CHECK(s.quantile(0.999) <= s.max());
        }
    });
    std::vector<std::thread> writers;
    for (int t = 0; t < threads; t++) {
        writers.emplace_back([&, t] {
            for (uint64_t v : samples[t]) {
                h.record(v);
            }
        });
    }
    for (auto& w : writers) {
        w.join();
    }
    done = true;
    reader.join();
    const mdp::histogram s = h.snapshot();
    CHECK_EQ(s.count(), reference.count());
    CHECK_EQ(s.sum(), reference.sum());
    CHECK_EQ(s.max(), reference.max());
    for (double q : { 0.0, 0.5, 0.9, 0.95, 0.99, 0.999, 1.0 }) {
        CHECK_EQ(s.quantile(q), reference.quantile(q));
    }
}

// Two instances send to each other, histograms and trace on, while threads poll the statistics and
// read the trace: the summaries only grow, and nothing races (thread sanitizer).
static void polled_under_load()
{
    constexpr int N = 4000;
    mdp::context a(base_config(true, 128)), b(base_config(true, 128));
    a.start();
    b.start();
    const mdp::peer_id ab = a.connect(b.local_endpoint());
    const mdp::peer_id ba = b.connect(a.local_endpoint());
    std::atomic<bool> stop{ false };
    std::atomic<int> polls{ 0 };
    auto poll = [&](mdp::context& c) {
        uint64_t confirm = 0, wait = 0, records = 0, last_max = 0;
        std::vector<mdp::message_record> rec;
        while (!stop) {
            const mdp::stats s = c.stats_snapshot();
            CHECK(s.latency.confirm.count >= confirm);
            CHECK(s.latency.receive_wait.count >= wait);
            CHECK(s.latency.confirm.max_ns >= last_max);
            CHECK(s.trace.records >= records);
            CHECK(s.trace.records >= s.trace.overwritten);
            confirm = s.latency.confirm.count;
            wait = s.latency.receive_wait.count;
            records = s.trace.records;
            last_max = s.latency.confirm.max_ns;
            for (const auto& p : s.peers) {
                CHECK(p.latency.confirm.count <= s.latency.confirm.count + 1000); // a snapshot is not an instant
            }
            rec.clear();
            c.message_trace(rec);
            CHECK(rec.size() <= 128);
            CHECK(!mdp::stats_to_json(s).empty());
            polls++;
        }
    };
    std::vector<std::thread> pollers;
    for (mdp::context* c : { &a, &b, &a, &b }) {
        pollers.emplace_back(poll, std::ref(*c));
    }
    auto traffic = [&](mdp::context& from, mdp::context& to, mdp::peer_id target, std::atomic<int>& got) {
        mdp::buffer payload(256);
        std::fill(payload.span().begin(), payload.span().end(), std::byte{ 7 });
        int sent = 0;
        std::vector<mdp::received_message> in;
        std::vector<mdp::event> ev;
        auto end = std::chrono::steady_clock::now() + 30s;
        while ((sent < N || got < N) && std::chrono::steady_clock::now() < end) {
            if (sent < N && from.send(target, payload.cspan()).status == mdp::send_status::ok) {
                sent++;
            }
            in.clear();
            got += static_cast<int>(from.receive(in, 64, 0ms));
            ev.clear();
            from.poll_events(ev, 64, 0ms);
        }
        (void)to;
    };
    std::atomic<int> got_a{ 0 }, got_b{ 0 };
    std::thread ta(traffic, std::ref(a), std::ref(b), ab, std::ref(got_a));
    std::thread tb(traffic, std::ref(b), std::ref(a), ba, std::ref(got_b));
    ta.join();
    tb.join();
    std::this_thread::sleep_for(200ms);
    stop = true;
    for (auto& t : pollers) {
        t.join();
    }
    a.stop();
    b.stop();
    CHECK_EQ(got_a.load(), N);
    CHECK_EQ(got_b.load(), N);
    for (mdp::context* c : { &a, &b }) {
        const mdp::stats s = c->stats_snapshot();
        CHECK_EQ(s.latency.receive_wait.count, static_cast<uint64_t>(N));
        CHECK_EQ(s.latency.confirm.count, s.counters.messages_confirmed);
        CHECK_EQ(s.latency.confirm.sum_ns, s.latency.queue_wait.sum_ns + s.latency.network.sum_ns);
    }
    CHECK(polls > 10);
}

// What the engine counts is of one moment in the totals and in the figures of a peer. The sender's filter holds its engine
// at a confirmation, the snapshot is asked for while it is held, and the engine goes on: totals read before the engine is
// waited for would not have that confirmation, which the peer's figures have.
static void totals_and_peers_of_one_moment()
{
    std::atomic<bool> armed{ false };
    std::atomic<bool> held{ false };
    std::atomic<bool> release{ false };
    mdp::config cfg = base_config(true, 0);
    cfg.filter = [&](mdp::filter_direction d, const mdp::endpoint&, std::span<const std::byte>) {
        if (d == mdp::filter_direction::rx && armed && !release) {
            held = true;
            while (!release) {
                std::this_thread::sleep_for(1ms);
            }
        }
        return mdp::filter_verdict{};
    };
    mdp::context b(base_config(true, 0));
    mdp::context a(cfg);
    b.start();
    a.start();
    const mdp::peer_id to_b = a.connect(b.local_endpoint());
    const std::array<std::byte, 100> payload{};
    CHECK(a.send(to_b, payload).status == mdp::send_status::ok);
    std::this_thread::sleep_for(100ms); // the two have met
    armed = true;
    for (int i = 0; i < 100; i++) {
        CHECK(a.send(to_b, payload).status == mdp::send_status::ok);
    }
    const auto give_up = std::chrono::steady_clock::now() + 10s;
    while (!held && std::chrono::steady_clock::now() < give_up) {
        std::this_thread::sleep_for(1ms);
    }
    CHECK(held.load());
    std::this_thread::sleep_for(50ms); // the confirmations wait in the sender's socket
    mdp::stats s;
    std::thread asker([&] { s = a.stats_snapshot(); });
    std::this_thread::sleep_for(50ms);
    release = true;
    asker.join();
    CHECK_EQ(s.peers.size(), size_t{ 1 });
    if (s.peers.size() == 1) {
        CHECK_EQ(s.peers[0].latency.confirm.count, s.latency.confirm.count);
    }
    a.stop(0ms);
    b.stop(0ms);
}

int main()
{
    identities();
    arriving_while_read(false);
    arriving_while_read(true);
    off();
    timed_out();
    concurrent_histogram_exact();
    polled_under_load();
    totals_and_peers_of_one_moment();
    return CHECK_RESULT();
}
