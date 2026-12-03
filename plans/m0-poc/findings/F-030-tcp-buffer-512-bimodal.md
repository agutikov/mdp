# F-030 — the framed-TCP baseline at a 512 B read buffer runs in two clusters of rate (`tcp_buffer_iops`)

**Kind:** performance (measurement, a baseline; the library is not involved). **Status:** confirmed
(`tools/witnesses/F-030`, two takes), open: found by P4-S2 (`tcp_buffer_iops`, the 512 B point).

One-way 1 KiB messages over `tcp_framed`, 4 CPUs (2, 4, 6, 8), the sweep's own spec (5 repeats of 10 s). The point with a read
buffer of 512 B gave 487.5, 1155.3, 1137.3, 1148.2 and 1135.0 thousand messages a second in the sweep (range / median 58.7 %,
sweep limit 10 %, noise bound of the `iops` class 6 %), and 1114.6, 1140.8, 498.0, 987.8 and 482.0 thousand in a second take; the
points at 64 B, 4 KiB, 32 KiB and 128 KiB read buffers stay within 4.2 % (`results/tcp_buffer_iops.md`). The CPU per message
follows the rate (about 1.65 against 3.2 microseconds), every verdict holds and every run is eligible, so the report prints the
median of a point whose repeats are in two groups.

```
$ tools/witnesses/F-030/run.sh
bufsize=512: 5 repeats, largest / smallest rate above 2
bufsize=4096: 5 repeats, largest / smallest rate at most 2
```

**What is known.** A by-hand pair (`taskset`, scratch, four repeats of 4 s each) with both processes on CPUs 2 and 4 gave 0.46,
0.48, 1.11 and 0.47 million a second; on the single CPU 2, 0.60 three times; on CPUs 2 and 3 (SMT siblings) 0.40, 0.51, 0.40. So the
two clusters need two CPUs to run on, which fits a placement the scheduler chooses per run (the runner pins the pair to the set,
not each process to a CPU); that was not read back per process and is **not established**. The fast cluster is 2.4 times the rate
of the 4 KiB buffer and above iperf2's TCP (0.67 million a second at 1 KiB, `results/env.md`): a rate above the "ceiling" of a
baseline that checks every byte is the reason this is filed.

**Consequence for P4.** The 512 B read buffer is listed in `results/tcp_buffer_iops.md` with the two clusters named on the page
([s2-results](../p4-baseline/s2-results.md)); its median is not a ceiling. Which CPU each process ran on is not in the run record;
P4-S8 (profiling) is where it is read.
