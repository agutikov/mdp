#include "timing.h"

#include "mdp/histogram.h"
#include "mdp/stats.h"

#include <algorithm>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <vector>

namespace mdp {

namespace {

// The percentiles the summaries report.
constexpr double p50_rank = 0.50;
constexpr double p95_rank = 0.95;
constexpr double p99_rank = 0.99;
constexpr double p999_rank = 0.999;

void fill(latency_summary& s, const histogram& h)
{
    s.count = h.count();
    s.sum_ns = h.sum();
    s.p50_ns = h.quantile(p50_rank);
    s.p95_ns = h.quantile(p95_rank);
    s.p99_ns = h.quantile(p99_rank);
    s.p999_ns = h.quantile(p999_rank);
    s.max_ns = h.max();
}

void fill(count_summary& s, const histogram& h)
{
    s.count = h.count();
    s.sum = h.sum();
    s.p50 = h.quantile(p50_rank);
    s.p95 = h.quantile(p95_rank);
    s.p99 = h.quantile(p99_rank);
    s.p999 = h.quantile(p999_rank);
    s.max = h.max();
}

} // namespace

latencies latency_set::summary() const
{
    latencies out;
    size_t i = 0;
#define X(name, desc) fill(out.name, h_[i++].snapshot());
    MDP_LATENCY_KINDS(X)
#undef X
    return out;
}

recovery_stats recovery_set::summary() const
{
    recovery_stats out;
    size_t i = 0;
#define X(name, desc) fill(out.name, h_[i++].snapshot());
    MDP_RECOVERY_TIMES(X)
    MDP_RECOVERY_COUNTS(X)
#undef X
    out.episodes_unrecovered = unrecovered_.load(std::memory_order_relaxed);
    return out;
}

void trace_ring::record(const message_record& r)
{
    if (ring_.empty()) {
        return;
    }
    std::scoped_lock lock(mutex_);
    ring_[records_ % ring_.size()] = r;
    records_++;
}

size_t trace_ring::read(std::vector<message_record>& out) const
{
    std::scoped_lock lock(mutex_);
    const uint64_t held = std::min<uint64_t>(records_, ring_.size());
    const uint64_t first = records_ - held;
    out.reserve(out.size() + held);
    for (uint64_t i = first; i < records_; i++) {
        out.push_back(ring_[i % ring_.size()]);
    }
    return held;
}

trace_stats trace_ring::summary() const
{
    std::scoped_lock lock(mutex_);
    trace_stats s;
    s.capacity = ring_.size();
    s.records = records_;
    s.overwritten = records_ > ring_.size() ? records_ - ring_.size() : 0;
    return s;
}

} // namespace mdp
