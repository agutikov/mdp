#pragma once

// Timing state of an instance: the latency histograms (per peer and for the
// instance) and the message trace ring. Both exist only when configured; the
// code that records into them tests one pointer.

#include "mdp/histogram.h"
#include "mdp/stats.h"
#include "sender_window.h"

#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <mutex>
#include <vector>

namespace mdp {

// The kinds of mdp::latencies, in the order of MDP_LATENCY_KINDS.
// NOLINTNEXTLINE(performance-enum-size): its values index arrays
enum class latency_kind : size_t
{
#define X(name, desc) name,
    MDP_LATENCY_KINDS(X)
#undef X
    count_,
};

// One histogram per kind: 4 KiB each, allocated once when the instance or the peer is created.
class latency_set
{
public:
    void record(latency_kind kind, std::chrono::steady_clock::duration d)
    {
        const int64_t ns = std::chrono::duration_cast<std::chrono::nanoseconds>(d).count();
        h_[static_cast<size_t>(kind)].record(ns > 0 ? static_cast<uint64_t>(ns) : 0);
    }

    [[nodiscard]] latencies summary() const;

private:
    std::array<concurrent_histogram, static_cast<size_t>(latency_kind::count_)> h_;
};

// The distributions of a recovery_set: MDP_RECOVERY_TIMES, then MDP_RECOVERY_COUNTS, in their order.
// NOLINTNEXTLINE(performance-enum-size): its values index arrays
enum class recovery_kind : size_t
{
#define X(name, desc) name,
    MDP_RECOVERY_TIMES(X)
    MDP_RECOVERY_COUNTS(X)
#undef X
        count_,
};

// The recovery distributions of one scope (a peer, or the instance): five histograms, 20 KiB,
// allocated when the instance or the peer is created, and the count of unrecovered episodes.
class recovery_set
{
public:
    void retransmission(std::chrono::steady_clock::duration d) { time(recovery_kind::retransmission_latency, d); }
    void recovered(std::chrono::steady_clock::duration d) { time(recovery_kind::recovery_time, d); }
    void unrecovered() { unrecovered_.fetch_add(1, std::memory_order_relaxed); }
    void retry_count(uint64_t k) { of(recovery_kind::retry_count).record(k); }
    void block_retries(uint64_t k) { of(recovery_kind::block_retry_count).record(k); }
    void reorder_distance(uint64_t d) { of(recovery_kind::reorder_distance).record(d); }

    [[nodiscard]] recovery_stats summary() const;

private:
    concurrent_histogram& of(recovery_kind kind) { return h_[static_cast<size_t>(kind)]; }
    void time(recovery_kind kind, std::chrono::steady_clock::duration d)
    {
        const int64_t ns = std::chrono::duration_cast<std::chrono::nanoseconds>(d).count();
        of(kind).record(ns > 0 ? static_cast<uint64_t>(ns) : 0);
    }

    std::array<concurrent_histogram, static_cast<size_t>(recovery_kind::count_)> h_; // in the order of recovery_kind
    std::atomic<uint64_t> unrecovered_{ 0 };
};

// What a sender window reports about recovery, recorded for the peer and for the instance.
class recovery_tap final : public recovery_observer
{
public:
    recovery_tap(recovery_set& peer, recovery_set& instance) : peer_(peer), instance_(instance) {}

    void retransmission(std::chrono::steady_clock::duration d) override
    {
        peer_.retransmission(d), instance_.retransmission(d);
    }
    void block_retries(uint32_t k) override { peer_.block_retries(k), instance_.block_retries(k); }
    void recovered(std::chrono::steady_clock::duration d) override { peer_.recovered(d), instance_.recovered(d); }
    void unrecovered() override { peer_.unrecovered(), instance_.unrecovered(); }

private:
    recovery_set& peer_;     // NOLINT(cppcoreguidelines-avoid-const-or-ref-data-members): the owner outlives the tap
    recovery_set& instance_; // NOLINT(cppcoreguidelines-avoid-const-or-ref-data-members): the instance outlives its peers
};

// A fixed-size ring of message records. record() overwrites the oldest record
// when the ring is full. Safe from any thread; the lock is a leaf (nothing else is
// taken while it is held).
class trace_ring
{
public:
    explicit trace_ring(size_t capacity) : ring_(capacity) {}

    void record(const message_record& r);

    // Appends the records in the ring, oldest first.
    size_t read(std::vector<message_record>& out) const;

    trace_stats summary() const;

private:
    mutable std::mutex mutex_;
    std::vector<message_record> ring_; // fixed size, never reallocated
    uint64_t records_ = 0;             // written so far; the next one goes to slot records_ % capacity
};

inline int64_t to_ns(std::chrono::steady_clock::time_point t)
{
    return std::chrono::duration_cast<std::chrono::nanoseconds>(t.time_since_epoch()).count();
}

} // namespace mdp
