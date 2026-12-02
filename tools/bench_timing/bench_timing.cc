// Microbenchmark of the library's timing code: what one sample costs, per thread, on one pinned CPU.
//   steady_clock::now()      the stamp itself (the library takes it anyway; shown for scale)
//   histogram record         one insertion into a single-writer histogram
//   concurrent record        one insertion into the concurrent histogram (relaxed atomics)
//   confirmed message        what a confirmed message costs with the histograms on: 3 kinds x 2 scopes
//   trace record             one record into the message trace ring (a short lock)
// usage: bench_timing [cpu]
#include "mdp/histogram.h"
#include "timing.h"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <pthread.h>
#include <sched.h>

using clk = std::chrono::steady_clock;

template<class F>
static double ns_per(F&& f, long n = 20'000'000)
{
    for (long i = 0; i < n / 10; i++) {
        f(i);
    }
    auto t0 = clk::now();
    for (long i = 0; i < n; i++) {
        f(i);
    }
    return std::chrono::duration<double, std::nano>(clk::now() - t0).count() / static_cast<double>(n);
}

int main(int argc, char** argv)
{
    cpu_set_t set;
    CPU_ZERO(&set);
    CPU_SET(argc > 1 ? atoi(argv[1]) : 2, &set);
    pthread_setaffinity_np(pthread_self(), sizeof(set), &set);

    volatile uint64_t sink = 0;
    mdp::histogram h;
    mdp::concurrent_histogram ch;
    mdp::latency_set a, b;
    mdp::trace_ring ring(65536);
    mdp::message_record rec;

    std::printf("steady_clock::now()      %6.1f ns\n", ns_per([&](long) { sink = static_cast<uint64_t>(clk::now().time_since_epoch().count()); }));
    // Values spread over many buckets, as latencies are.
    auto value = [](long i) { return static_cast<uint64_t>(1000 + (i * 2654435761u) % 3'000'000); };
    std::printf("histogram record         %6.1f ns\n", ns_per([&](long i) { h.record(value(i)); }));
    std::printf("concurrent record        %6.1f ns\n", ns_per([&](long i) { ch.record(value(i)); }));
    std::printf("confirmed message (3 kinds x 2 scopes)  %6.1f ns\n", ns_per([&](long i) {
                    for (mdp::latency_set* s : { &a, &b }) {
                        s->record(mdp::latency_kind::queue_wait, std::chrono::nanoseconds(value(i)));
                        s->record(mdp::latency_kind::confirm, std::chrono::nanoseconds(value(i) + 500));
                        s->record(mdp::latency_kind::network, std::chrono::nanoseconds(value(i) + 1000));
                    }
                }));
    std::printf("trace record             %6.1f ns\n", ns_per([&](long i) {
                    rec.id = static_cast<uint64_t>(i);
                    ring.record(rec);
                }));
    sink = h.quantile(0.99) + ch.snapshot().quantile(0.99) + a.summary().confirm.p99_ns;
    (void)sink;
    return 0;
}
