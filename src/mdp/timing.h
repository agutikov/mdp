#pragma once

// Timing state of an instance: the latency histograms (per peer and for the
// instance) and the message trace ring. Both exist only when configured; the
// code that records into them tests one pointer.

#include "mdp/histogram.h"
#include "mdp/stats.h"

#include <chrono>
#include <cstdint>
#include <mutex>
#include <vector>

namespace mdp {

// The kinds of mdp::latencies, in the order of MDP_LATENCY_KINDS.
enum class latency_kind : size_t
{
#define X(name, desc) name,
    MDP_LATENCY_KINDS(X)
#undef X
    count_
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

    latencies summary() const;

private:
    concurrent_histogram h_[static_cast<size_t>(latency_kind::count_)];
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
