#include "sampler.h"

#include "units.h"
#include "verdicts.h"

#include <cstdint>
#include <fstream>
#include <time.h> // NOLINT(modernize-deprecated-headers): POSIX clock_gettime() and its clocks are declared here
#include <unistd.h>

namespace peer {

bool read_resident_bytes(uint64_t& bytes)
{
    std::ifstream f("/proc/self/statm");
    uint64_t size = 0;
    uint64_t resident = 0; // pages
    if (!(f >> size >> resident)) {
        return false;
    }
    bytes = resident * static_cast<uint64_t>(sysconf(_SC_PAGESIZE));
    return true;
}

namespace {

// The real-time clock is read on both sides of the monotonic one, again (a few times) until the two readings
// are this close.
constexpr int clock_read_attempts = 5;
constexpr uint64_t close_clock_read_ns = 100'000;

uint64_t to_ns(const timespec& t)
{
    return (static_cast<uint64_t>(t.tv_sec) * ns_per_s) + static_cast<uint64_t>(t.tv_nsec);
}

} // namespace

void read_clocks(uint64_t& mono_ns, uint64_t& real_ns)
{
    timespec r1{};
    timespec m{};
    timespec r2{};
    for (int attempt = 0; attempt < clock_read_attempts; attempt++) {
        clock_gettime(CLOCK_REALTIME, &r1);
        clock_gettime(CLOCK_MONOTONIC, &m);
        clock_gettime(CLOCK_REALTIME, &r2);
        if (to_ns(r2) - to_ns(r1) < close_clock_read_ns) {
            break;
        }
    }
    mono_ns = to_ns(m);
    real_ns = (to_ns(r1) + to_ns(r2)) / 2;
}

sample sample_buffer::now(uint64_t progress)
{
    sample s;
    read_clocks(s.mono_ns, s.real_ns);
    s.progress = progress;
    uint64_t rss = 0;
    if (read_resident_bytes(rss)) {
        s.rss_bytes = rss;
    } else {
        rss_available_ = false;
    }
    return s;
}

void sample_buffer::push(const sample& s)
{
    samples_.push_back(s);
    if (samples_.size() >= capacity) {
        size_t keep = 0;
        for (size_t i = 0; i < samples_.size(); i += 2) {
            samples_[keep++] = samples_[i];
        }
        samples_.resize(keep);
        stride_ *= 2;
        interval_ns_ *= 2;
    }
}

} // namespace peer
