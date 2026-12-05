#pragma once

// The samples the memory and clock verdicts are judged on: one per 1024 messages of progress (or per 50 ms, whichever
// comes first), from /proc/self/statm and the clocks. Fixed memory: at most `capacity` samples; when full, every second
// sample is dropped and the sampling stride doubles. No library type: mdp_peer and the benchmark baselines share it.

#include "verdicts.h"

#include <cstdint>
#include <vector>

namespace peer {

// Resident memory of this process in bytes; false when /proc/self/statm cannot be read.
bool read_resident_bytes(uint64_t& bytes);

// The monotonic clock, and the real-time clock read between two reads of itself (retried when a read was slow, so
// that a preemption between the reads is not mistaken for a step). Nanoseconds.
void read_clocks(uint64_t& mono_ns, uint64_t& real_ns);

// The samples of a run, in fixed memory (no library type: the benchmark baselines use it too).
class sample_buffer
{
public:
    static constexpr size_t capacity = 4096;
    static constexpr uint64_t base_stride = 1024;
    static constexpr int64_t base_interval_ns = 50'000'000;

    // Keeps `s` (thins the series when full).
    void push(const sample& s);
    // Takes a sample of the clocks and the resident memory now, with the given progress; the caller fills the gauges
    // and calls push().
    sample now(uint64_t progress);
    // Messages of progress and nanoseconds to the next sample (they double each time the series is thinned).
    [[nodiscard]] uint64_t stride() const { return stride_; }
    [[nodiscard]] int64_t interval_ns() const { return interval_ns_; }

    [[nodiscard]] const std::vector<sample>& samples() const { return samples_; }
    [[nodiscard]] bool rss_available() const { return rss_available_; }

private:
    std::vector<sample> samples_;
    uint64_t stride_ = base_stride;
    int64_t interval_ns_ = base_interval_ns;
    bool rss_available_ = true;
};

} // namespace peer
