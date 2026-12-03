#include "series.h"

#include <time.h>
#include <unistd.h>

#include <cstdio>

namespace peer {

bool read_resident_bytes(uint64_t& bytes)
{
    FILE* f = fopen("/proc/self/statm", "r");
    if (!f) {
        return false;
    }
    unsigned long long size = 0, resident = 0;
    int n = fscanf(f, "%llu %llu", &size, &resident);
    fclose(f);
    if (n != 2) {
        return false;
    }
    bytes = static_cast<uint64_t>(resident) * static_cast<uint64_t>(sysconf(_SC_PAGESIZE));
    return true;
}

static uint64_t to_ns(const timespec& t)
{
    return static_cast<uint64_t>(t.tv_sec) * 1'000'000'000ull + static_cast<uint64_t>(t.tv_nsec);
}

void read_clocks(uint64_t& mono_ns, uint64_t& real_ns)
{
    timespec r1{}, m{}, r2{};
    for (int attempt = 0; attempt < 5; attempt++) {
        clock_gettime(CLOCK_REALTIME, &r1);
        clock_gettime(CLOCK_MONOTONIC, &m);
        clock_gettime(CLOCK_REALTIME, &r2);
        if (to_ns(r2) - to_ns(r1) < 100'000) {
            break;
        }
    }
    mono_ns = to_ns(m);
    real_ns = (to_ns(r1) + to_ns(r2)) / 2;
}

void series_recorder::take(uint64_t progress, const mdp::stats& st)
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
    s.pending_transmissions = st.gauges.pending_transmissions;
    s.delivery_queue_length = st.gauges.delivery_queue_length;
    s.incomplete_messages = st.gauges.incomplete_messages;
    s.reassembly_bytes = st.gauges.reassembly_bytes;
    s.peers = st.peers.size();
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
