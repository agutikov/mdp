#pragma once

// The series the memory and clock verdicts are judged on: one sample per 1024 messages of progress (or per 50 ms,
// whichever comes first), taken by the peer's own threads from /proc/self/statm, the library's gauges and the clocks.
// Fixed memory: at most `capacity` samples; when full, every second sample is dropped and the sampling stride doubles.

#include "verdicts.h"

#include "mdp/stats.h"

#include <cstdint>
#include <vector>

namespace peer {

// Resident memory of this process in bytes; false when /proc/self/statm cannot be read.
bool read_resident_bytes(uint64_t& bytes);

// The monotonic clock, and the real-time clock read between two reads of itself (retried when a read was slow, so
// that a preemption between the reads is not mistaken for a step). Nanoseconds.
void read_clocks(uint64_t& mono_ns, uint64_t& real_ns);

class series_recorder
{
public:
    static constexpr size_t capacity = 4096;
    static constexpr uint64_t base_stride = 1024;
    static constexpr int64_t base_interval_ns = 50'000'000;

    // Takes a sample now.
    void take(uint64_t progress, const mdp::stats& st);
    // Messages of progress and nanoseconds to the next sample (they double each time the series is thinned).
    uint64_t stride() const { return stride_; }
    int64_t interval_ns() const { return interval_ns_; }

    const std::vector<sample>& samples() const { return samples_; }
    bool rss_available() const { return rss_available_; }

private:
    std::vector<sample> samples_;
    uint64_t stride_ = base_stride;
    int64_t interval_ns_ = base_interval_ns;
    bool rss_available_ = true;
};

} // namespace peer
