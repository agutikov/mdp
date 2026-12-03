// Allocations of the timing code. This executable replaces the global operator new with one that
// counts (a test-only hook of this binary; the library has none), per thread, and holds three things.
//
//   1. Recording a sample, a recovery sample or a trace record allocates nothing: the structures are allocated when the
//      instance or the peer is created.
//   2. The library's own timing sites allocate nothing: the same events published, and the same
//      messages queued for the application, make exactly the same number of allocations with the
//      timing off, with the histograms on and with the histograms and the trace on (an instance that is
//      not started, driven by one thread, so that the counts are exact).
//   3. The same for the calls an application makes on a running pair of instances: receive() of a
//      queue of messages and poll_events() of a queue of events.
#include "check.h"

#include "instance.h"
#include "mdp/context.h"
#include "timing.h"

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <new>
#include <thread>
#include <vector>

using namespace std::chrono_literals;

static std::atomic<uint64_t> g_allocations{ 0 }; // all threads
static thread_local uint64_t t_allocations = 0;  // the calling thread

void* operator new(std::size_t n)
{
    g_allocations.fetch_add(1, std::memory_order_relaxed);
    t_allocations++;
    if (void* p = std::malloc(n ? n : 1)) {
        return p;
    }
    throw std::bad_alloc();
}
void* operator new[](std::size_t n)
{
    return operator new(n);
}
void* operator new(std::size_t n, std::align_val_t al)
{
    g_allocations.fetch_add(1, std::memory_order_relaxed);
    t_allocations++;
    void* p = nullptr;
    if (posix_memalign(&p, static_cast<size_t>(al), n ? n : 1) != 0) {
        throw std::bad_alloc();
    }
    return p;
}
void* operator new[](std::size_t n, std::align_val_t al)
{
    return operator new(n, al);
}
void operator delete(void* p) noexcept
{
    std::free(p);
}
void operator delete[](void* p) noexcept
{
    std::free(p);
}
void operator delete(void* p, std::size_t) noexcept
{
    std::free(p);
}
void operator delete[](void* p, std::size_t) noexcept
{
    std::free(p);
}
void operator delete(void* p, std::align_val_t) noexcept
{
    std::free(p);
}
void operator delete[](void* p, std::align_val_t) noexcept
{
    std::free(p);
}
void operator delete(void* p, std::size_t, std::align_val_t) noexcept
{
    std::free(p);
}
void operator delete[](void* p, std::size_t, std::align_val_t) noexcept
{
    std::free(p);
}

static uint64_t allocations()
{
    return g_allocations.load(std::memory_order_relaxed);
}

static void recording_allocates_nothing()
{
    mdp::latency_set set;
    mdp::trace_ring ring(64);
    mdp::message_record rec;
    rec.kind = mdp::record_kind::confirmed;
    std::vector<mdp::message_record> out;
    out.reserve(64);
    const uint64_t before = allocations();
    for (int i = 0; i < 200000; i++) {
        set.record(mdp::latency_kind::confirm, std::chrono::nanoseconds(1000 + i));
        set.record(mdp::latency_kind::queue_wait, std::chrono::nanoseconds(i));
        rec.id = static_cast<uint64_t>(i);
        ring.record(rec);
    }
    CHECK_EQ(allocations() - before, 0u);
    CHECK_EQ(ring.read(out), 64u);
    const mdp::latencies l = set.summary();
    CHECK_EQ(l.confirm.count, 200000u);

    // the recovery distributions too
    mdp::recovery_set recovery;
    const uint64_t before_recovery = allocations();
    for (int i = 0; i < 200000; i++) {
        recovery.retransmission(std::chrono::nanoseconds(1000 + i));
        recovery.recovered(std::chrono::nanoseconds(i));
        recovery.retry_count(static_cast<uint64_t>(i % 5));
        recovery.block_retries(static_cast<uint64_t>(i % 3));
        recovery.reorder_distance(static_cast<uint64_t>(1 + i % 100));
        recovery.unrecovered();
    }
    CHECK_EQ(allocations() - before_recovery, 0u);
    const mdp::recovery_stats r = recovery.summary();
    CHECK_EQ(r.retransmission_latency.count, 200000u);
    CHECK_EQ(r.retry_count.count, 200000u);
    CHECK_EQ(r.episodes_unrecovered, 200000u);
}

static mdp::config config_of(bool histograms, size_t trace, bool recovery = false)
{
    mdp::config cfg;
    cfg.listen = mdp::resolve("127.0.0.1", "0");
    cfg.log.level = spdlog::level::warn;
    cfg.latency_histograms = histograms;
    cfg.message_trace_capacity = trace;
    cfg.recovery_histograms = recovery;
    return cfg;
}

struct mode
{
    const char* name;
    bool histograms;
    size_t trace;
    bool recovery;
};
static const mode modes[] = { { "off", false, 0, false },
                              { "histograms", true, 0, false },
                              { "histograms and trace", true, 256, false },
                              { "all, recovery too", true, 256, true } };
constexpr size_t mode_count = sizeof(modes) / sizeof(modes[0]);

// The allocations of this thread for 20000 confirmed messages published as events and 20000 received
// messages queued for the application, on an instance that is not started.
static uint64_t instance_sites(const mode& m, uint64_t& timed)
{
    mdp::context::impl in(config_of(m.histograms, m.trace, m.recovery));
    auto peer = in.peers.get_or_create_peer(mdp::resolve("127.0.0.1", "9"));
    const auto now = std::chrono::steady_clock::now();
    std::vector<mdp::sender_window::event> events;
    for (uint64_t id = 1; id <= 100; id++) {
        events.push_back({ mdp::sender_window::event_kind::received, id, now - 3ms, now - 2ms, 200 });
    }
    std::vector<mdp::buffer> payloads;
    for (int i = 0; i < 1000; i++) {
        payloads.emplace_back(200);
    }
    const uint64_t before = t_allocations;
    for (int round = 0; round < 200; round++) {
        in.publish_events(*peer, events, now);
    }
    for (int i = 0; i < 1000; i++) {
        CHECK(in.deliver(peer, static_cast<uint64_t>(i + 1), std::move(payloads[static_cast<size_t>(i)])));
    }
    const uint64_t during = t_allocations - before;
    timed = in.latency ? in.latency->summary().confirm.count : 0;
    if (m.recovery) {
        CHECK_EQ(in.recovery->summary().retry_count.count, 20000u); // the recovery sites did run
    }
    return during;
}

static void instance_sites_allocate_the_same()
{
    uint64_t counts[mode_count], timed[mode_count];
    for (size_t i = 0; i < mode_count; i++) {
        counts[i] = instance_sites(modes[i], timed[i]);
        std::printf("%-22s: %llu allocations for 20000 events and 1000 received messages\n",
                    modes[i].name,
                    static_cast<unsigned long long>(counts[i]));
    }
    CHECK_EQ(timed[0], 0u);
    CHECK_EQ(timed[1], 20000u); // the timing did run
    CHECK_EQ(timed[2], 20000u);
    CHECK_EQ(timed[3], 20000u);
    CHECK(counts[0] > 0);
    CHECK_EQ(counts[1], counts[0]);
    CHECK_EQ(counts[2], counts[0]);
    CHECK_EQ(counts[3], counts[0]);
}

// What an application thread allocates in receive() and poll_events() of full queues.
static void application_calls(const mode& m, uint64_t& receive_allocs, uint64_t& events_allocs)
{
    constexpr int N = 2000;
    mdp::context a(config_of(m.histograms, m.trace, m.recovery)), b(config_of(m.histograms, m.trace, m.recovery));
    a.start();
    b.start();
    const mdp::peer_id to = a.connect(b.local_endpoint());
    mdp::buffer payload(200);
    std::fill(payload.span().begin(), payload.span().end(), std::byte{ 3 });
    int sent = 0;
    auto end = std::chrono::steady_clock::now() + 30s;
    auto queued = [&] { return b.stats_snapshot().gauges.delivery_queue_length; };
    auto confirmed = [&] { return a.stats_snapshot().counters.messages_confirmed_received; };
    while ((sent < N || queued() < N || confirmed() < N) && std::chrono::steady_clock::now() < end) {
        if (sent < N && a.send(to, payload.cspan()).status == mdp::send_status::ok) {
            sent++;
        } else {
            std::this_thread::sleep_for(1ms);
        }
    }
    CHECK_EQ(queued(), static_cast<uint64_t>(N));
    CHECK_EQ(confirmed(), static_cast<uint64_t>(N));
    std::vector<mdp::received_message> got;
    got.reserve(N);
    std::vector<mdp::event> events;
    events.reserve(2 * N);
    uint64_t before = t_allocations;
    CHECK_EQ(b.receive(got, N, 0ms), static_cast<size_t>(N));
    receive_allocs = t_allocations - before;
    before = t_allocations;
    CHECK(a.poll_events(events, 2 * N, 0ms) >= static_cast<size_t>(N));
    events_allocs = t_allocations - before;
    a.stop();
    b.stop();
}

static void application_calls_allocate_the_same()
{
    uint64_t r[mode_count], e[mode_count];
    for (size_t i = 0; i < mode_count; i++) {
        application_calls(modes[i], r[i], e[i]);
        std::printf("%-22s: receive() of 2000 messages %llu allocations, poll_events() %llu\n",
                    modes[i].name,
                    static_cast<unsigned long long>(r[i]),
                    static_cast<unsigned long long>(e[i]));
    }
    CHECK_EQ(r[1], r[0]);
    CHECK_EQ(r[2], r[0]);
    CHECK_EQ(r[3], r[0]);
    CHECK_EQ(e[1], e[0]);
    CHECK_EQ(e[2], e[0]);
    CHECK_EQ(e[3], e[0]);
}

int main()
{
    recording_allocates_nothing();
    instance_sites_allocate_the_same();
    application_calls_allocate_the_same();
    return CHECK_RESULT();
}
