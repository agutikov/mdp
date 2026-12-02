# P2-S2 overhead of the library's timing

What it costs to switch the timing on, taken once, with the commands. **Orientation only,
platform profile `balanced`** (AC on, governor `powersave`, `energy_performance_preference`
`balance_performance`; the owner's rule is AC plus `performance` before a number is a result). Every
number below carries that label; none is a result. Host: i9-14900HX, kernel 7.3.4,
`perf_event_paranoid` 2 (user-space counters only; kernel time is in the CPU seconds, not in the cycles).

## What is measured

| Question | Command | Reading |
| --- | --- | --- |
| Does off allocate or branch more than one test? | `meson test -C build timing_alloc` | recording a sample or a trace record: 0 allocations over 200000 calls; the same 20000 events published and 1000 messages queued make exactly 1090 allocations with the timing off, with the histograms and with the histograms and the trace; `receive()` of 2000 messages 4012 allocations in all three, `poll_events()` 0. Counts are of the calling thread, so they are exact (a whole-process count varied by 5 % run to run and was dropped as a verdict). |
| What does one sample cost? | `tools/bench_timing/run.sh 2` (one pinned P-core, `-O2`) | `steady_clock::now()` 32-38 ns (taken by the library anyway); single-writer histogram insertion 5 ns; concurrent histogram insertion 22-27 ns; a confirmed message with the histograms on (3 kinds into the peer and the instance set) 142-143 ns; one trace record (lock, 56 bytes) 13-15 ns. Three runs, spread under 10 %. |
| What does it cost end to end? | `tools/overhead_timing.py --repeats 7 --count 200000` | below |

Off: the diff adds one pointer test per event published (`context::impl::time_outcome`), one per
message returned by `receive()` and one per message entering the receive queue
(`stamp_received`); the stamps the library keeps (`queued_at`, the round's `now`) were already
read, and `event` grew by 24 bytes of stamps that are copied, never read, when off.

## End to end

Two `mdp_peer` processes on loopback, 1 KiB messages (one datagram), closed loop, 256 in flight,
200000 messages, every thread on its own physical P-core (CPUs 0, 2, 4 and 6, 8, 10), the four modes
interleaved over 7 repeats, medians. Release build (`tools/bench_build.sh`). `perf stat -e
cycles:u,instructions:u` per process (summed over both; user space only). Output as written by the script:

```
mode               msg/s (median)  spread     cpu us/msg   cycles/msg  instr/msg  vs off (cpu)
off                    122436    4.7%        15.66       23667      41120  +0.0%
histograms             122499    3.8%        15.49       23195      39714  -1.1%
trace                  122543    6.1%        15.39       24355      41712  -1.7%
histograms+trace       122858    5.8%        15.72       24396      41194  +0.4%
```

`cpu us/msg` is the user plus system CPU of both processes per message (getrusage); `spread` is
(max - min) / median of the rate over the repeats. Reading: the differences between the modes (at most 3.4 %
of the instructions, the sign changing from one column to the next) are inside the run-to-run spread
of 4-6 %, so the end-to-end cost of the timing in this scenario is not distinguishable from zero. The microbenchmark
gives the size that is hidden in that noise: with the histograms on, a message costs about 143 ns at the
sender (confirmation) plus a stamp (35 ns) and two insertions (about 50 ns) at the receiver, about 230 ns of
15 500 ns of CPU per message, 1.5 %. That is an estimate from two measurements, not a measurement of the
whole; it leaves out cache effects of the 16 KiB per peer.

## Not measured

- Under the `performance` profile (the numbers above are orientation only).
- Many peers (memory is 16 KiB per peer with the histograms, as much again for the instance; stats snapshots walk
  512 buckets per histogram).
- The trace under contention from several application threads calling `receive()` (one lock).
