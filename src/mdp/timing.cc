#include "timing.h"

#include <algorithm>

namespace mdp {

latencies latency_set::summary() const
{
    latencies out;
    size_t i = 0;
#define X(name, desc)                                                                                                          \
    {                                                                                                                          \
        const histogram h = h_[i++].snapshot();                                                                                \
        latency_summary& s = out.name;                                                                                         \
        s.count = h.count();                                                                                                   \
        s.sum_ns = h.sum();                                                                                                    \
        s.p50_ns = h.quantile(0.50);                                                                                           \
        s.p95_ns = h.quantile(0.95);                                                                                           \
        s.p99_ns = h.quantile(0.99);                                                                                           \
        s.p999_ns = h.quantile(0.999);                                                                                         \
        s.max_ns = h.max();                                                                                                    \
    }
    MDP_LATENCY_KINDS(X)
#undef X
    return out;
}

recovery_stats recovery_set::summary() const
{
    recovery_stats out;
    size_t i = 0;
#define X(name, desc)                                                                                                          \
    {                                                                                                                          \
        const histogram h = h_[i++].snapshot();                                                                                \
        latency_summary& s = out.name;                                                                                         \
        s.count = h.count();                                                                                                   \
        s.sum_ns = h.sum();                                                                                                    \
        s.p50_ns = h.quantile(0.50);                                                                                           \
        s.p95_ns = h.quantile(0.95);                                                                                           \
        s.p99_ns = h.quantile(0.99);                                                                                           \
        s.p999_ns = h.quantile(0.999);                                                                                         \
        s.max_ns = h.max();                                                                                                    \
    }
    MDP_RECOVERY_TIMES(X)
#undef X
#define X(name, desc)                                                                                                          \
    {                                                                                                                          \
        const histogram h = h_[i++].snapshot();                                                                                \
        count_summary& s = out.name;                                                                                           \
        s.count = h.count();                                                                                                   \
        s.sum = h.sum();                                                                                                       \
        s.p50 = h.quantile(0.50);                                                                                              \
        s.p95 = h.quantile(0.95);                                                                                              \
        s.p99 = h.quantile(0.99);                                                                                              \
        s.p999 = h.quantile(0.999);                                                                                            \
        s.max = h.max();                                                                                                       \
    }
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
    std::lock_guard<std::mutex> lock(mutex_);
    ring_[records_ % ring_.size()] = r;
    records_++;
}

size_t trace_ring::read(std::vector<message_record>& out) const
{
    std::lock_guard<std::mutex> lock(mutex_);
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
    std::lock_guard<std::mutex> lock(mutex_);
    trace_stats s;
    s.capacity = ring_.size();
    s.records = records_;
    s.overwritten = records_ > ring_.size() ? records_ - ring_.size() : 0;
    return s;
}

} // namespace mdp
