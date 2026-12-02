// The percentiles of mdp_peer's log-linear latency histogram against an exact sorted reference, on
// random data (seeded): uniform, two clusters, heavy tail. The estimate of the q-quantile is the
// upper bound of the bucket holding the sample of rank floor(q * n) in sorted order, so it is never
// below that sample and below it times 9/8 (exact for samples under 8); it never exceeds the
// maximum, and percentiles do not decrease with q.
#include "check.h"
#include "mdp/histogram.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <random>
#include <vector>

static void one(const char* name, const std::vector<uint64_t>& samples)
{
    mdp::histogram h;
    for (uint64_t v : samples) {
        h.record(v);
    }
    std::vector<uint64_t> sorted = samples;
    std::sort(sorted.begin(), sorted.end());
    const size_t n = sorted.size();
    CHECK_EQ(h.count(), n);
    CHECK_EQ(h.max(), sorted.back());
    uint64_t previous = 0;
    for (double q : { 0.0, 0.01, 0.1, 0.5, 0.9, 0.95, 0.99, 0.999, 0.9999, 1.0 }) {
        size_t rank = static_cast<size_t>(q * static_cast<double>(n));
        uint64_t ref = rank >= n ? sorted.back() : sorted[rank];
        uint64_t got = h.quantile(q);
        bool below = got >= ref;
        bool above = ref < 8 ? got == ref : got * 8 <= ref * 9;
        if (!below || !above) {
            std::fprintf(stderr,
                         "%s q=%g: reference %llu, histogram %llu\n",
                         name,
                         q,
                         static_cast<unsigned long long>(ref),
                         static_cast<unsigned long long>(got));
        }
        CHECK(below);
        CHECK(above);
        CHECK(got <= h.max());
        CHECK(got >= previous);
        previous = got;
    }
    CHECK(h.mean() >= static_cast<double>(sorted.front()) && h.mean() <= static_cast<double>(sorted.back()));
}

int main()
{
    std::mt19937_64 rng(12345);
    const size_t n = 200000;
    std::vector<uint64_t> uniform, bimodal, heavy, tiny;
    std::uniform_int_distribution<uint64_t> u(1000, 5'000'000);
    std::normal_distribution<double> fast(50'000, 5'000), slow(20'000'000, 2'000'000), lg(11.0, 2.0);
    std::bernoulli_distribution rare(0.01);
    std::uniform_int_distribution<uint64_t> small(0, 20);
    for (size_t i = 0; i < n; i++) {
        uniform.push_back(u(rng));
        bimodal.push_back(static_cast<uint64_t>(std::max(1.0, rare(rng) ? slow(rng) : fast(rng))));
        heavy.push_back(static_cast<uint64_t>(std::exp(lg(rng))));
        tiny.push_back(small(rng));
    }
    one("uniform", uniform);
    one("bimodal", bimodal);
    one("heavy tail", heavy);
    one("tiny values", tiny);
    return CHECK_RESULT();
}
