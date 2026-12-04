# P4-S6 results: scalability (peers, topologies, cores)

State: **orientation only, profile=balanced, governor=powersave** (AC on) for every number of the peers and topology sweeps (`reqresp_incast`, `reqresp_topology`, `topology_iops`, `peers_iops`); the **cores** rows (section 4) are S1's runs, taken
under **orientation only, profile=performance, governor=powersave** (S1 page), and are not set beside the others: no table row pools two profiles, `tools/bench/scaling.py` keeps the profile and the governor of each run's fingerprint as part of the point.
The profile was read at the start (`balanced`, AC on) and sampled every 10 to 20 s to the end (`balanced`, `ac=1` throughout the taken runs; each run also records it in its fingerprint). **The host left AC and `balanced` once**: from 02:47 to 03:41 it was on battery in the
`low-power` profile; the runs taken in that interval (14 complete runs of `reqresp_topology`, 2 of `topology_iops`, 1 interrupted, and the failed ones among them) are set aside in a git-ignored scratch folder, not in any table, and the points were taken again on AC
once it was back (`balanced`, governor `powersave`, as before). From the resumption a watcher would have stopped the runner the moment the state left AC + `balanced` (it did not have to). Nothing was changed on the host. The points of `reqresp_topology` and `topology_iops` therefore come from two sittings in one state.
Every number is orientation only; ratios against other pages are not carried (their calibrations differ).

Tables per sweep: `results/<sweep>.md` and `.csv` (build commit, sweep file, repeats, range, IQR, spread, fingerprint, eligibility, runs left out and why), from `python3 tools/bench/report.py runs --out results --orientation` (`--check` re-derives them byte for byte from the git-ignored `runs/`).
The columns the report does not carry (jain index, the utilization of every thread, the first saturated resource, the peer table and confirmation state) are **`python3 tools/bench/scaling.py runs <sweep> [--state]`** (new in this stage, held by `tests/bench/test_scaling_tools.py`). It reads a run
the way `overload.py` does (the power state and a collector that could not take its stability figure are tolerated), so its run counts can be larger than the report's "used" (the report leaves out `collector_missing`; the tables say which). Sweeps at their own spec (no `--quick`): 5 repeats of 10 s, warm-up 2 s, 8 CPUs pinned (0, 2, ..., 14: one hardware
thread per physical core, shared by every process of the run), loopback (MTU 65536; the request/response rows use 4 KiB blocks, labelled loopback-only), release build `tools/bench_build.sh`, commit `484319daabbc` for every run (the library, `mdp_peer` and the baselines are the tree of F-036's fix). Noise bound of the classes: `results/noise.json` (`reqresp` 6 %, `iops` 6 %); the sweeps' own spread limit is 15 %.
**No row is "eligible"** (the label is the governor's, as in S3); every verdict of every counted run holds except where a table says otherwise.

How to read the utilization columns: the utilization of a thread is its CPU seconds over the seconds the collector watched it (1 = one hardware thread busy all the time; the run's warm-up, drain and linger are in the denominator), of the budget the CPU of all processes over (CPUs x the longest observation). The library's threads
are `mdp-recv` and `mdp-send`; the peer's own are `peer-rx` (the application's receive loop of `mdp_peer`: it verifies every payload), `peer-evt`, `peer-gen` (the generator) and the main thread; a baseline has one thread. **First saturated** is the highest of them if it is at or above 0.85, else "none" and the highest is named: then the rate is held
down by something that is not CPU (a sleep, a window, a queue, a lock).

## What was taken

| sweep | variants | runs taken | in the report | left out, and why |
| --- | --- | --- | --- | --- |
| `reqresp_incast` (4 KiB request/response, 16 open per requester, N = 1 .. 64 requesters on one responder) | library, `tcp_framed` | 70 | 67 | 3 `tcp_framed` runs at 1 requester: `collector_missing` (stability) |
| `reqresp_topology` (the same, 4 peers, 1:1, N:1, 1:N, N:N) | library, `tcp_framed` | 30 complete + 10 failed | 29 | 1 `tcp_framed` run (`collector_missing`); the 10 failed runs are the baseline at 1:N and N:N, which exits at its argument check (F-039; set aside with the runs taken on battery, reproduced by the witness) |
| `topology_iops` (one-way 1 KiB, 4 peers) | library, `tcp_framed`, `udp_mmsg` | 35 complete + 5 failed | 34 | 1 library run at N:N (`noisy_neighbour`); `udp_mmsg` N:1 failed 5 of 5 (F-040); the baselines at 1:N and N:N are not run (F-039) |
| `peers_iops` (one-way 1 KiB, N = 1 .. 64 senders on one receiver) | library, `tcp_framed`, `udp_mmsg` | see below | 71 | 5 excluded (`collector_missing`, `noisy_neighbour`, `bounded_memory`); 9 not run: failed |
| `reqresp_cores`, `cores_iops` (cores 1, 2, 4, 8, unrestricted) | library, `tcp_framed`, `udp_mmsg` (+ iperf2 one-way) | S1's runs, not retaken | S1's | none new: read again with `scaling.py` |

`peers_iops`: `tcp_framed` 35 runs (2 at 64 senders `collector_missing`); the library 35 runs plus one retake of 32 and 64 senders (64 senders: 5 of 5 failed their record in the first take, 2 of 5 in the retake, 3 failed again: F-029; one of the 2 failed `bounded_memory`, so **64 senders rest on one run**);
`udp_mmsg` 10 runs at 1 and 2 senders (1 failed at 2) and **one repeat** at 4, 8, 16, 32 and 64 senders, each failed (F-040): a failed run held the runner for 2 to 12 minutes, so the raw UDP points were taken once (a deviation from the sweep's 5 repeats, O-113).
A stray retake started with the tree changed (`dirty_tree`) was set aside as well; the points taken are clean.

Commands (the runner skips complete runs; a failed run is taken again when the sweep is invoked again):

```
python3 tools/bench/run.py reqresp_incast ; python3 tools/bench/run.py reqresp_topology --only variant=unoptimized
python3 tools/bench/run.py reqresp_topology --only variant=tcp_framed --only value=1:1,N:1
python3 tools/bench/run.py topology_iops --only variant=unoptimized ; python3 tools/bench/run.py topology_iops --only variant=tcp_framed,udp_mmsg --only value=1:1,N:1
python3 tools/bench/run.py peers_iops --only variant=unoptimized,tcp_framed ; python3 tools/bench/run.py peers_iops --only variant=udp_mmsg --only value=1,2
python3 tools/bench/report.py runs --out results --orientation
python3 tools/bench/scaling.py runs reqresp_incast ; python3 tools/bench/scaling.py runs reqresp_incast --state     # likewise reqresp_topology, topology_iops, peers_iops, reqresp_cores, cores_iops
python3 tools/bench/eviction_probe.py --peers 1,8,64
```

## 0. The primary workload: N:1 incast of 4 KiB request/response (Q-013, W-7)

N requesters (`mdp_peer`, one context each) keep 16 requests open each against one responder; the same with framed TCP (one connection per requester). Achieved is the sum of the requesters' rates, median of the repeats, the spread (range over median) in brackets;
per requester is the mean; the jain index $J = (\sum x_i)^2 / (n \sum x_i^2)$ is over the requesters' own rates (1 is equal; the lowest of the runs in brackets); the round trips are the histogram's buckets (steps of about 12 %), the worst requester's. Command: `python3 tools/bench/scaling.py runs reqresp_incast` (round trips and the report's counts from `results/reqresp_incast.md`).

| requesters | variant | runs (report: used / taken) | requests/s (spread) | per requester /s | jain (lowest of runs) | smallest / largest over mean | round trip p50 / p99 ms (worst requester) | cpu ns / request | budget used | first saturated | second |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| 1 | tcp_framed | 2 / 5 | 8.84e+04 (2%) | 8.84e+04 | 1 (1) | 1 / 1 | 0.115 / 0.238 | 1.629e+04 | 0.18 | none (highest: resp/tcp_framed 0.72) | req/tcp_framed 0.71 |
| 2 | tcp_framed | 5 / 5 | 1.142e+05 (1.5%) | 5.71e+04 | 1 (1) | 1 / 1 | 0.295 / 0.328 | 1.699e+04 | 0.24 | saturated: resp/tcp_framed 0.87 | req2/tcp_framed 0.53 |
| 4 | tcp_framed | 5 / 5 | 1.138e+05 (0.58%) | 2.84e+04 | 1 (1) | 0.998 / 1 | 0.59 / 0.655 | 1.777e+04 | 0.25 | saturated: resp/tcp_framed 0.87 | req4/tcp_framed 0.29 |
| 8 | tcp_framed | 5 / 5 | 1.136e+05 (2.9%) | 1.42e+04 | 0.9999 (0.9999) | 0.993 / 1.02 | 1.18 / 1.31 | 1.795e+04 | 0.25 | saturated: resp/tcp_framed 0.86 | CPU budget 0.25 |
| 16 | tcp_framed | 5 / 5 | 1.142e+05 (4.1%) | 7.14e+03 | 0.9994 (0.9987) | 0.981 / 1.07 | 2.36 / 2.62 | 1.824e+04 | 0.25 | saturated: resp/tcp_framed 0.86 | CPU budget 0.25 |
| 32 | tcp_framed | 5 / 5 | 1.174e+05 (2.9%) | 3.67e+03 | 0.9852 (0.9821) | 0.934 / 1.45 | 4.72 / 5.24 | 1.925e+04 | 0.24 | saturated: resp/tcp_framed 0.85 | CPU budget 0.24 |
| 64 | tcp_framed | 5 / 5 | 1.505e+05 (2.3%) | 2.35e+03 | 0.7591 (0.7496) | 0.751 / 3.9 | 9.44 / 10.5 | 1.945e+04 | 0.16 | none (highest: resp/tcp_framed 0.83) | CPU budget 0.16 |
| 1 | unoptimized | 5 / 5 | 1.025e+04 (2.6%) | 1.03e+04 | 1 (1) | 1 / 1 | 1.31 / 2.62 | 7.946e+04 | 0.098 | none (highest: resp/peer-rx 0.17) | req/peer-rx 0.10 |
| 2 | unoptimized | 5 / 5 | 2.091e+04 (3%) | 1.05e+04 | 1 (1) | 0.997 / 1 | 1.31 / 2.88 | 6.538e+04 | 0.16 | none (highest: resp/peer-rx 0.27) | CPU budget 0.16 |
| 4 | unoptimized | 5 / 5 | 4.034e+04 (0.82%) | 1.01e+04 | 0.9999 (0.9999) | 0.99 / 1.01 | 1.44 / 3.15 | 4.875e+04 | 0.23 | none (highest: resp/peer-rx 0.37) | CPU budget 0.23 |
| 8 | unoptimized | 5 / 5 | 7.47e+04 (0.89%) | 9.34e+03 | 0.9995 (0.9995) | 0.974 / 1.03 | 1.7 / 3.41 | 3.647e+04 | 0.32 | none (highest: resp/peer-rx 0.50) | CPU budget 0.32 |
| 16 | unoptimized | 5 / 5 | 1.178e+05 (0.46%) | 7.36e+03 | 0.9982 (0.998) | 0.945 / 1.08 | 2.36 / 4.19 | 3.577e+04 | 0.49 | none (highest: resp/peer-rx 0.77) | CPU budget 0.49 |
| 32 | unoptimized | 5 / 5 | 1.335e+05 (1.3%) | 4.17e+03 | 0.9991 (0.9988) | 0.969 / 1.09 | 3.93 / 6.82 | 4.026e+04 | 0.58 | none (highest: resp/peer-rx 0.82) | CPU budget 0.58 |
| 64 | unoptimized | 5 / 5 | 1.824e+05 (21%) | 2.85e+03 | 0.8474 (0.7987) | 0.719 / 2.32 | 7.34 / 12.6 | 4.551e+04 | 0.57 | none (highest: resp/peer-rx 0.77) | CPU budget 0.57 |

Read as: **the library's aggregate rate grows with the requesters** (10.3 thousand requests/s at 1, 117.8 at 16: 11.5 times; 133.5 at 32; 182.4 at 64 with a spread of 21 %, above the 15 % limit: not told from noise) while **the rate of one requester falls** from 10.3 to 7.4 thousand at 16 and 2.9 at 64 (a requester at 1 reads the 1 ms sender loop and the confirmation timing: 16 open
at 10 thousand/s is a mean round trip of 1.6 ms, p50 1.3 ms, F-008). Framed TCP's aggregate is **flat at 114 thousand/s from 2 to 32 requesters, its one responder thread at 0.85 to 0.87 busy** (saturated), and then **rises to 150 thousand at 64 with an unequal sharing** ($J$ = 0.76; the smallest connection gets 0.75 and the largest 3.9 times the mean): the aggregate there is bought with fairness; not examined.
The library is the lower below 16 requesters (library over framed TCP: 0.12 at 1, 0.18 at 2, 0.35 at 4, 0.66 at 8), within noise at 16 (1.03) and above it at 32 and 64 (1.14 and 1.21, the last with the library's wide spread): **the crossover is near 16 requesters, with the library paying 36 to 46 thousand CPU ns per request against framed TCP's 16 to 19 thousand.**
Sharing among the requesters is equal for the library ($J \geq$ 0.998 to 32 requesters; 0.85 at 64, smallest 0.72 and largest 2.3 times the mean, with the wide spread) and for framed TCP to 16 ($J \geq$ 0.999). The round trip grows by queueing (Little's law: 1 024 requests open at 64 requesters over 182 thousand/s is 5.6 ms; p50 7.3 ms).
**Receiver socket drops (W-7): none** in any run of this table (kernel drops per request 0 and the library's receive-queue refusals 0, state table below): 64 requesters with 16 open each is 4 MiB of requests in flight, the granted socket buffer; the closed loop with a cap does not show the drops that the one-way rows do (section 2).

**First saturated resource.** Library: none at or above 0.85 at any count. Up to 8 requesters the highest is the responder's application thread (0.17 to 0.50) and the rate is held down by latency; from 16 requesters the highest is **the responder's `peer-rx`, the test peer's own verifying thread, at 0.77 (16), 0.82 (32), 0.77 (64)**, the library's two threads at 0.56 at most (receive 0.33 to 0.38, send 0.48 to 0.56),
and the budget (8 CPUs) at 0.49 to 0.58: the curve is flattening towards a limit of the peer's verification before the library's threads are busy; that the library's own threads are not the limit is read from these columns, and what limits the 64-requester point is not established. Framed TCP: the responder's single thread (0.85 to 0.87 from 2 requesters).

## 1. Topologies, N = 4 (`reqresp_topology`, `topology_iops`)

Request/response, 16 open per requester (`python3 tools/bench/scaling.py runs reqresp_topology`; round trips from `results/reqresp_topology.md`). 1:N is one requester calling four responders (16 open spread over them), N:N every requester calling every responder (a 4 x 4 mesh of contexts, **not** four independent pairs). The baselines have no 1:N and no N:N (F-039).

| topology | variant | runs (report: used / taken) | achieved /s (spread) | per source /s | jain (lowest of runs) | smallest / largest over mean | round trip p50 / p99 ms | cpu ns / msg | budget used | first saturated | second |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| 1:1 | tcp_framed | 4 / 5 | 8.766e+04 (3.8%) | 8.77e+04 | 1 (1) | 1 / 1 | 0.115 / 0.229 | 1.628e+04 | 0.18 | none (highest: resp/tcp_framed 0.72) | req/tcp_framed 0.71 |
| N:1 | tcp_framed | 5 / 5 | 1.14e+05 (0.79%) | 2.85e+04 | 1 (1) | 0.998 / 1 | 0.59 / 0.655 | 1.778e+04 | 0.25 | saturated: resp/tcp_framed 0.87 | req4/tcp_framed 0.29 |
| 1:1 | unoptimized | 5 / 5 | 1.043e+04 (5%) | 1.04e+04 | 1 (1) | 1 / 1 | 1.31 / 2.62 | 7.886e+04 | 0.096 | none (highest: resp/peer-rx 0.16) | req/peer-rx 0.10 |
| 1:N | unoptimized | 5 / 5 | 1.248e+04 (0.94%) | 1.25e+04 | 1 (1) | 1 / 1 | 1.18 / 2.36 | 9.964e+04 | 0.15 | none (highest: CPU budget 0.15) | req/peer-rx 0.13 |
| N:1 | unoptimized | 5 / 5 | 4.039e+04 (1.7%) | 1.01e+04 | 0.9999 (0.9999) | 0.989 / 1.01 | 1.44 / 3.15 | 4.964e+04 | 0.24 | none (highest: resp/peer-rx 0.38) | CPU budget 0.24 |
| N:N | unoptimized | 5 / 5 | 4.823e+04 (1.5%) | 1.21e+04 | 1 (1) | 0.995 / 1 | 1.31 / 2.62 | 5.317e+04 | 0.3 | none (highest: CPU budget 0.30) | resp1/peer-rx 0.11 |

One-way 1 KiB messages (`python3 tools/bench/scaling.py runs topology_iops`):

| topology | variant | runs | achieved /s (spread) | per source /s | jain (lowest of runs) | smallest / largest over mean | cpu ns / msg | budget used | first saturated | second |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| 1:1 | tcp_framed | 5 | 3.331e+05 (0.84%) | 3.33e+05 | 1 (1) | 1 / 1 | 4516 | 0.19 | none (highest: resp/tcp_framed 0.77) | req/tcp_framed 0.73 |
| N:1 | tcp_framed | 5 | 1.277e+06 (0.95%) | 3.19e+05 | 1 (1) | 1 / 1 | 1966 | 0.31 | saturated: resp/tcp_framed 0.96 | req4/tcp_framed 0.38 |
| 1:1 | udp_mmsg | 5 | 4.874e+05 (2.3%) | 4.87e+05 | 1 (1) | 1 / 1 | 2974 | 0.17 | none (highest: req/udp_mmsg 0.73) | resp/udp_mmsg 0.64 |
| 1:1 | unoptimized | 5 | 2.464e+05 (7.9%) | 2.46e+05 | 1 (1) | 1 / 1 | 1.02e+04 | 0.31 | none (highest: resp/mdp-send 0.53) | resp/peer-rx 0.43 |
| 1:N | unoptimized | 5 | 4.428e+05 (2.2%) | 4.43e+05 | 1 (1) | 1 / 1 | 1.056e+04 | 0.56 | none (highest: req/peer-gen 0.65) | req/mdp-send 0.59 |
| N:1 | unoptimized | 5 | 2.548e+05 (52%) | 6.37e+04 | 0.9855 (0.7911) | 0.872 / 1.14 | 1.102e+04 | 0.3 | none (highest: resp/mdp-send 0.55) | resp/peer-rx 0.37 |
| N:N | unoptimized | 4 | 8.94e+05 (2.5%) | 2.24e+05 | 1 (0.9999) | 0.992 / 1.01 | 7942 | 0.84 | none (highest: CPU budget 0.84) | resp4/mdp-send 0.34 |

Read as: **the same program gives the same answer in two sweeps** (invariance: 1:1 is the incast's 1 requester, 10.4 against 10.3 thousand requests/s; N:1 with 4 is the incast's 4, 40.4 against 40.3 thousand). Request/response: the library's 1:N is 1.2 times 1:1 (one requester over four contexts), N:1 is 3.9 times, **N:N 4.6 times** (48.2 thousand), always with equal shares ($J \geq$ 0.9999) and the highest thread nowhere above 0.38 (CPU budget at most 0.30):
latency-bound, not CPU-bound. One-way: **1:N is 1.8 times 1:1** (443 against 246 thousand messages/s) with the requester's generator thread at 0.65 and its send thread at 0.59; **N:1 does not scale** (255 thousand, spread 52 %, lowest run's $J$ 0.79: F-041); **N:N is 3.6 times 1:1** (894 thousand messages/s) and the closest to a CPU limit of any library row: **the budget of 8 CPUs at 0.84** (no single thread above 0.34). Framed TCP N:1 one-way is 1.28 million
messages/s, its responder thread at 0.96 (saturated), 3.8 times its 1:1. Raw UDP N:1 one-way did not end (F-040).

## 2. One-way N:1, senders 1 to 64 (`peers_iops`)

`python3 tools/bench/scaling.py runs peers_iops`; the library's point at 64 senders is one run (above).

| senders | variant | runs | achieved /s (spread) | per source /s | jain (lowest of runs) | smallest / largest over mean | cpu ns / msg | budget used | first saturated | second |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| 1 | tcp_framed | 5 | 3.269e+05 (4.9%) | 3.27e+05 | 1 (1) | 1 / 1 | 4535 | 0.18 | none (highest: resp/tcp_framed 0.76) | req/tcp_framed 0.72 |
| 2 | tcp_framed | 5 | 7.95e+05 (52%) | 3.97e+05 | 0.9976 (0.9127) | 0.951 / 1.05 | 2932 | 0.31 | saturated: resp/tcp_framed 0.90 | req1/tcp_framed 0.80 |
| 4 | tcp_framed | 5 | 1.279e+06 (2.3%) | 3.2e+05 | 1 (1) | 0.999 / 1 | 1966 | 0.31 | saturated: resp/tcp_framed 0.96 | req2/tcp_framed 0.38 |
| 8 | tcp_framed | 5 | 1.259e+06 (1.6%) | 1.57e+05 | 1 (0.9998) | 0.997 / 1.01 | 2036 | 0.32 | saturated: resp/tcp_framed 0.96 | CPU budget 0.32 |
| 16 | tcp_framed | 5 | 1.266e+06 (0.66%) | 7.91e+04 | 0.9996 (0.9989) | 0.977 / 1.05 | 2043 | 0.31 | saturated: resp/tcp_framed 0.96 | CPU budget 0.31 |
| 32 | tcp_framed | 5 | 1.31e+06 (1.5%) | 4.09e+04 | 0.9936 (0.9926) | 0.94 / 1.27 | 2099 | 0.31 | saturated: resp/tcp_framed 0.95 | CPU budget 0.31 |
| 64 | tcp_framed | 5 | 1.628e+06 (15%) | 2.54e+04 | 0.867 (0.742) | 0.785 / 2.53 | 2164 | 0.24 | saturated: resp/tcp_framed 0.94 | CPU budget 0.24 |
| 1 | udp_mmsg | 5 | 4.93e+05 (2.1%) | 4.93e+05 | 1 (1) | 1 / 1 | 2929 | 0.17 | none (highest: req/udp_mmsg 0.73) | resp/udp_mmsg 0.64 |
| 2 | udp_mmsg | 4 | 9.709e+05 (1.9%) | 4.85e+05 | 1 (1) | 0.999 / 1 | 2644 | 0.3 | saturated: resp/udp_mmsg 0.95 | req2/udp_mmsg 0.74 |
| 1 | unoptimized | 4 | 2.474e+05 (4.4%) | 2.47e+05 | 1 (1) | 1 / 1 | 1.018e+04 | 0.31 | none (highest: resp/mdp-send 0.52) | resp/peer-rx 0.43 |
| 2 | unoptimized | 4 | 2.332e+05 (7%) | 1.17e+05 | 0.9949 (0.9806) | 0.929 / 1.07 | 1.081e+04 | 0.3 | none (highest: resp/mdp-send 0.51) | resp/peer-rx 0.38 |
| 4 | unoptimized | 5 | 2.996e+05 (34%) | 7.49e+04 | 0.9554 (0.9319) | 0.725 / 1.31 | 1.058e+04 | 0.33 | none (highest: resp/mdp-send 0.59) | resp/peer-rx 0.42 |
| 8 | unoptimized | 5 | 3.208e+05 (12%) | 4.01e+04 | 0.8755 (0.6978) | 0.509 / 1.63 | 1.11e+04 | 0.36 | none (highest: resp/mdp-send 0.69) | resp/peer-rx 0.43 |
| 16 | unoptimized | 5 | 2.899e+05 (13%) | 1.81e+04 | 0.722 (0.6958) | 0.185 / 2.2 | 1.254e+04 | 0.29 | none (highest: resp/mdp-send 0.59) | resp/peer-rx 0.32 |
| 32 | unoptimized | 5 | 2.529e+05 (14%) | 7.9e+03 | 0.5818 (0.5244) | 0.397 / 4.43 | 1.482e+04 | 0.33 | none (highest: resp/mdp-send 0.61) | CPU budget 0.33 |
| 64 | unoptimized | 1 | 2.998e+05 (0%) | 4.68e+03 | 0.9323 (0.9323) | 0.542 / 1.62 | 1.955e+04 | 0.35 | none (highest: resp/mdp-send 0.58) | CPU budget 0.35 |

Read as: **the library's one-way aggregate does not scale with the senders** (247 thousand messages/s at 1, 300 at 4, 321 at 8, 253 at 32, 300 at 64 from one run; the spreads are 12 to 34 % from 4 senders up, above the 15 % limit) while **framed TCP reaches 1.28 million at 4 senders and holds it** (1.31 million at 32; 1.63 million at 64 with $J$ = 0.87, spread 15 %), its responder
thread at 0.95 to 0.96 (saturated); raw UDP at 2 senders 0.97 million, its receiver at 0.95. The library's sources share **unequally and worse with the count**: $J$ = 0.96 (4), 0.88 (8), 0.72 (16), 0.58 (32); at 32 the smallest source gets 0.40 and the largest 4.4 times the mean. No thread of the library is saturated (the responder's send thread, which carries the confirmations, is the highest at 0.5 to 0.7; receive 0.3 to 0.4;
CPU budget 0.29 to 0.36 of 8): **F-041** records this with a witness. CPU per message rises from 10.2 thousand ns at 1 sender to 14.8 at 32 and 19.5 at 64 against framed TCP's 4.5 falling to 2.0.

## 3. Peer table, pending-confirmation state and eviction

The responder's state, library only (`python3 tools/bench/scaling.py runs <sweep> --state`). "Pending confirmations" is the gauge of confirmations the instance holds, read from the verdict series (every 50 ms): its largest value and the last. "Kernel drops" are datagrams the kernel dropped on the processes' sockets (collector `sockets.drops`) per request or message sent.

`reqresp_incast`:

| peers | variant | runs | peers listed at the end / at most | pending confirmations at most / at the end | rss peak MiB | confirmation datagrams / message | confirmation bytes / msg | rx_queue_full | kernel drops / msg | peers evicted |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| 1 | unoptimized | 5 | 1 / 1 | 64078 / 58495 | 19.8 | 0.121 | 106 | 0 | 0 | 0 |
| 2 | unoptimized | 5 | 2 / 2 | 1.3182e+05 / 1.1828e+05 | 28.6 | 0.132 | 106.7 | 0 | 0 | 0 |
| 4 | unoptimized | 5 | 4 / 4 | 2.5372e+05 / 2.2854e+05 | 44.9 | 0.142 | 106.8 | 0 | 0 | 0 |
| 8 | unoptimized | 5 | 8 / 8 | 4.6396e+05 / 4.1948e+05 | 73.2 | 0.157 | 107.4 | 0 | 0 | 0 |
| 16 | unoptimized | 5 | 16 / 16 | 7.431e+05 / 6.4561e+05 | 111 | 0.226 | 111.1 | 0 | 0 | 0 |
| 32 | unoptimized | 5 | 32 / 32 | 8.0944e+05 / 6.5519e+05 | 122 | 0.312 | 117.7 | 0 | 0 | 0 |
| 64 | unoptimized | 5 | 64 / 64 | 7.6123e+05 / 4.5893e+05 | 121 | 0.4 | 124.9 | 0 | 0 | 0 |

`peers_iops`:

| peers | variant | runs | peers listed at the end / at most | pending confirmations at most / at the end | rss peak MiB | confirmation datagrams / message | confirmation bytes / msg | rx_queue_full | kernel drops / msg | peers evicted |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| 1 | unoptimized | 4 | 1 / 1 | 1.7445e+06 / 1.3956e+06 | 332 | 0.0666 | 55.37 | 2.53e+04 | 0.0084 | 0 |
| 2 | unoptimized | 4 | 2 / 2 | 1.6676e+06 / 1.2986e+06 | 275 | 0.0927 | 60.81 | 0 | 0.0644 | 0 |
| 4 | unoptimized | 5 | 4 / 4 | 2.144e+06 / 1.5206e+06 | 376 | 0.083 | 65.15 | 2.82e+03 | 0.0919 | 0 |
| 8 | unoptimized | 5 | 8 / 8 | 2.6907e+06 / 1.0902e+06 | 472 | 0.0779 | 72.44 | 1.21e+05 | 0.138 | 0 |
| 16 | unoptimized | 5 | 16 / 16 | 3.1647e+06 / 52252 | 552 | 0.0791 | 82.93 | 5.9e+05 | 0.132 | 0 |
| 32 | unoptimized | 5 | 32 / 32 | 4.0914e+06 / 2.1716e+05 | 714 | 0.076 | 90.64 | 1.28e+06 | 0.134 | 0 |
| 64 | unoptimized | 1 | 64 / 64 | 4.8912e+06 / 22895 | 886 | 0.0689 | 105.2 | 3.55e+06 | 0.121 | 0 |

`topology_iops` (1:1, 1:N, N:1, N:N):

| topology | variant | runs | peers listed at the end / at most | pending confirmations at most / at the end | rss peak MiB | confirmation datagrams / message | confirmation bytes / msg | rx_queue_full | kernel drops / msg | peers evicted |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| 1:1 | unoptimized | 5 | 1 / 1 | 1.719e+06 / 1.4154e+06 | 330 | 0.0679 | 55.38 | 2.4e+04 | 0.00976 | 0 |
| 1:N | unoptimized | 5 | 4 / 4 | 2.8145e+06 / 2.5179e+06 | 94.3 | 0.0666 | 51.09 | 0 | 0 | 0 |
| N:1 | unoptimized | 5 | 4 / 4 | 1.9708e+06 / 1.2165e+06 | 368 | 0.0844 | 65.44 | 0 | 0.111 | 0 |
| N:N | unoptimized | 4 | 16 / 16 | 6.022e+06 / 4.9911e+06 | 236 | 0.055 | 51.7 | 0 | 0.00565 | 0 |

* **Peer-table growth.** The table lists exactly the peers that spoke (N requesters: N peers at the end and at most, every count to 64; 16 at N:N); nothing is created beyond them in these runs (F-007: any datagram creates a peer, no admission, is not exercised here).
* **Pending-confirmation state** grows with the message count, **not with the peers**: its largest value over the rate is 6.1 to 6.3 s of traffic at 1 to 32 requesters (64 078 at 10 251/s, 131 820 at 20 907/s, 253 720 at 40 340/s, 463 960 at 74 696/s, 743 100 at 117 796/s, 809 440 at 133 539/s), so the retention of a delivered message is of the order of 6 seconds whatever the count of peers; the last value is 0.8 to 0.9 of it for 1 to 32 requesters and 0.6 at 64.
  The responder's resident size grows with it, from 19.8 MiB (1 requester) to 111 MiB (16), 122 (32) and 121 (64). One-way the gauge reaches 1.7 to 4.9 million entries and 275 to 886 MiB resident at the receiver (the key `max_pending_confirmations` bounds the unacknowledged confirmations of one peer, a different count: the two are not equated here). The bounded-memory verdict failed in one library run at 1 sender and one at 64 (listed above).
* **Confirmation overhead per message** (datagrams and bytes sent by the responder): request/response 0.12 to 0.40 datagrams and 106 to 125 bytes per message from 1 to 64 requesters (each datagram carries more confirmations when more traffic arrives; the bytes per message rise slowly); one-way 0.06 to 0.09 datagrams and 51 to 105 bytes.
* **Receive-queue refusals and kernel drops.** Request/response: none (0 and 0 at every count). One-way: the kernel drops 0.06 to 0.14 datagrams per message from 2 senders up, and the library refuses at its receive queue (`rx_queue_full`) 25 thousand at 1 sender, 0.12 million at 8 and 3.6 million at 64 (F-041). W-7 (a closed loop without flow control into one receiver) is visible one-way and not in the capped request/response loop.
* **Eviction** is not exercised by a 10 s run (a silent peer is evicted after `peer_heartbeat_timeout`, 10 s, and only when it holds nothing it still owes: `peers_evicted` is 0 in every run of this stage). The probe `tools/bench/eviction_probe.py` shortens the key to 1 s, runs N requesters for 2 s against one responder and lets the responder linger 12 s after the last source ended; a probe, not a measurement:
  `python3 tools/bench/eviction_probe.py --peers 1,8,64` (about a minute; with `--linger 6s` no peer had been evicted, with `--linger 10s` all had: the peer keeps what it still owes first, then the silence timer applies):

| requesters | peers listed at most | peers listed at the end | peers evicted | responses sent | every process exited 0 |
| --- | --- | --- | --- | --- | --- |
| 1 | 1 | 0 | 1 | 6562 | yes |
| 8 | 8 | 0 | 8 | 43891 | yes |
| 64 | 64 | 0 | 64 | 240442 | yes |

  **Every silent peer is evicted, at 1, 8 and 64 peers, and the responder's table is empty at the end**; what a returning peer meets (a new id, `stale_incarnation`) is not tested here.

## 4. Cores 1, 2, 4, 8 and unrestricted (S1's runs, profile=performance)

Taken in S1 under profile `performance`, governor `powersave` (orientation only), commit `382614a50500` (`git diff 382614a 7641146 -- src include` has no change to the library; the baselines changed only for the multi-requester responder, F-036, which one requester does not touch). **Not retaken** under `balanced`
(a different state; the cores rows are read inside their own state, all variants of one sweep together, O-113). One requester, 64 open (`reqresp_cores`) and one-way 1 KiB (`cores_iops`); the CPUs are those of the run, shared by both processes and the app thread; "unrestricted" is the 32 logical CPUs of the host. Commands: `python3 tools/bench/scaling.py runs reqresp_cores`, `... runs cores_iops`.

4 KiB request/response, 64 open:

| cores | variant | runs (report: used / taken) | achieved /s (spread) | per source /s | jain (lowest of runs) | smallest / largest over mean | round trip p50 / p99 ms | cpu ns / msg | budget used | first saturated | second |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| 1 | tcp_framed | 5 / 5 | 9.56e+04 (0.32%) | 9.56e+04 | 1 (1) | 1 / 1 | 0.524 / 0.59 | 9729 | 0.93 | saturated: CPU budget 0.93 | req/tcp_framed 0.46 |
| 2 | tcp_framed | 5 / 5 | 1.433e+05 (1.4%) | 1.43e+05 | 1 (1) | 1 / 1 | 0.262 / 0.59 | 1.063e+04 | 0.75 | none (highest: resp/tcp_framed 0.76) | CPU budget 0.75 |
| 4 | tcp_framed | 5 / 5 | 1.46e+05 (6.8%) | 1.46e+05 | 1 (1) | 1 / 1 | 0.262 / 0.59 | 1.061e+04 | 0.38 | none (highest: resp/tcp_framed 0.77) [4 of 5 runs name it] | req/tcp_framed 0.76 |
| 8 | tcp_framed | 5 / 5 | 1.501e+05 (0.53%) | 1.5e+05 | 1 (1) | 1 / 1 | 0.262 / 0.393 | 1.051e+04 | 0.2 | none (highest: resp/tcp_framed 0.79) | req/tcp_framed 0.79 |
| unrestricted | tcp_framed | 5 / 5 | 1.5e+05 (0.53%) | 1.5e+05 | 1 (1) | 1 / 1 | 0.262 / 0.393 | 1.053e+04 | 0.049 | none (highest: resp/tcp_framed 0.79) | req/tcp_framed 0.79 |
| 1 | udp_mmsg | 5 / 5 | 1.017e+05 (0.26%) | 1.02e+05 | 1 (1) | 1 / 1 | 0.524 / 0.59 | 9331 | 0.9 | saturated: CPU budget 0.90 | req/udp_mmsg 0.45 |
| 2 | udp_mmsg | 5 / 5 | 1.903e+05 (0.75%) | 1.9e+05 | 1 (1) | 1 / 1 | 0.295 / 0.36 | 9867 | 0.89 | saturated: req/udp_mmsg 0.89 | CPU budget 0.89 |
| 4 | udp_mmsg | 5 / 5 | 1.906e+05 (3.3%) | 1.91e+05 | 1 (1) | 1 / 1 | 0.295 / 0.36 | 9834 | 0.44 | saturated: req/udp_mmsg 0.89 | resp/udp_mmsg 0.89 |
| 8 | udp_mmsg | 5 / 5 | 1.903e+05 (0.46%) | 1.9e+05 | 1 (1) | 1 / 1 | 0.295 / 0.36 | 9874 | 0.22 | saturated: req/udp_mmsg 0.89 | resp/udp_mmsg 0.89 |
| unrestricted | udp_mmsg | 5 / 5 | 1.902e+05 (0.75%) | 1.9e+05 | 1 (1) | 1 / 1 | 0.295 / 0.36 | 9876 | 0.056 | saturated: req/udp_mmsg 0.89 | resp/udp_mmsg 0.89 |
| 1 | unoptimized | 5 / 5 | 3.793e+04 (3.7%) | 3.79e+04 | 1 (1) | 1 / 1 | 1.18 / 3.41 | 1.898e+04 | 0.7 | none (highest: CPU budget 0.70) | resp/peer-rx 0.17 |
| 2 | unoptimized | 5 / 5 | 3.146e+04 (1.5%) | 3.15e+04 | 1 (1) | 1 / 1 | 2.36 / 3.15 | 2.338e+04 | 0.35 | none (highest: CPU budget 0.35) | resp/peer-rx 0.14 |
| 4 | unoptimized | 5 / 5 | 2.843e+04 (0.93%) | 2.84e+04 | 1 (1) | 1 / 1 | 2.62 / 2.88 | 2.802e+04 | 0.19 | none (highest: CPU budget 0.19) | resp/peer-rx 0.14 |
| 8 | unoptimized | 5 / 5 | 3.012e+04 (2%) | 3.01e+04 | 1 (1) | 1 / 1 | 2.62 / 3.15 | 3.087e+04 | 0.11 | none (highest: resp/peer-rx 0.17) | resp/mdp-send 0.14 |
| unrestricted | unoptimized | 5 / 5 | 3.024e+04 (5%) | 3.02e+04 | 1 (1) | 1 / 1 | 2.36 / 3.41 | 3.304e+04 | 0.03 | none (highest: resp/peer-rx 0.18) | resp/mdp-send 0.15 |

One-way 1 KiB (iperf2 TCP is S1's ceiling, wire rate, never eligible):

| cores | variant | runs | achieved /s (spread) | per source /s | jain (lowest of runs) | smallest / largest over mean | cpu ns / msg | budget used | first saturated | second |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| 1 | iperf_tcp | 5 | 4.752e+05 (4.7%) | 4.75e+05 | 1 (1) | 1 / 1 | 1527 | 0.64 | none (highest: CPU budget 0.64) | sender/iperf 0.54 |
| 2 | iperf_tcp | 5 | 6.977e+05 (6.3%) | 6.98e+05 | 1 (1) | 1 / 1 | 1765 | 0.56 | none (highest: sender/iperf 0.64) | CPU budget 0.56 |
| 4 | iperf_tcp | 5 | 7.094e+05 (4.7%) | 7.09e+05 | 1 (1) | 1 / 1 | 1720 | 0.28 | none (highest: sender/iperf 0.61) | receiver/iperf 0.56 |
| 8 | iperf_tcp | 5 | 7.043e+05 (5.1%) | 7.04e+05 | 1 (1) | 1 / 1 | 1850 | 0.14 | none (highest: sender/iperf 0.65) | receiver/iperf 0.58 |
| unrestricted | iperf_tcp | 5 | 6.966e+05 (2.2%) | 6.97e+05 | 1 (1) | 1 / 1 | 1893 | 0.037 | none (highest: sender/iperf 0.66) | receiver/iperf 0.59 |
| 1 | tcp_framed | 5 | 3.364e+05 (2.4%) | 3.36e+05 | 1 (1) | 1 / 1 | 2550 | 0.86 | saturated: CPU budget 0.86 | req/tcp_framed 0.55 |
| 2 | tcp_framed | 5 | 4.791e+05 (4.5%) | 4.79e+05 | 1 (1) | 1 / 1 | 3141 | 0.75 | none (highest: resp/tcp_framed 0.76) | CPU budget 0.75 |
| 4 | tcp_framed | 5 | 4.885e+05 (2.5%) | 4.89e+05 | 1 (1) | 1 / 1 | 3097 | 0.38 | none (highest: resp/tcp_framed 0.77) | req/tcp_framed 0.73 |
| 8 | tcp_framed | 5 | 4.902e+05 (3.4%) | 4.9e+05 | 1 (1) | 1 / 1 | 3064 | 0.19 | none (highest: resp/tcp_framed 0.77) | req/tcp_framed 0.73 |
| unrestricted | tcp_framed | 5 | 4.88e+05 (4.5%) | 4.88e+05 | 1 (1) | 1 / 1 | 3080 | 0.047 | none (highest: resp/tcp_framed 0.77) | req/tcp_framed 0.73 |
| 1 | udp_mmsg | 5 | 4.068e+05 (1.7%) | 4.07e+05 | 1 (1) | 1 / 1 | 2171 | 0.84 | none (highest: CPU budget 0.84) | req/udp_mmsg 0.51 |
| 2 | udp_mmsg | 5 | 7.107e+05 (0.6%) | 7.11e+05 | 1 (1) | 1 / 1 | 2030 | 0.68 | none (highest: req/udp_mmsg 0.73) | CPU budget 0.68 |
| 4 | udp_mmsg | 5 | 7.244e+05 (0.74%) | 7.24e+05 | 1 (1) | 1 / 1 | 1999 | 0.34 | none (highest: req/udp_mmsg 0.73) | resp/udp_mmsg 0.64 |
| 8 | udp_mmsg | 5 | 7.217e+05 (0.9%) | 7.22e+05 | 1 (1) | 1 / 1 | 2006 | 0.17 | none (highest: req/udp_mmsg 0.73) | resp/udp_mmsg 0.64 |
| unrestricted | udp_mmsg | 5 | 7.228e+05 (2.4%) | 7.23e+05 | 1 (1) | 1 / 1 | 2012 | 0.043 | none (highest: req/udp_mmsg 0.73) | resp/udp_mmsg 0.64 |
| 1 | unoptimized | 5 | 1.893e+05 (4.8%) | 1.89e+05 | 1 (1) | 1 / 1 | 4915 | 0.91 | saturated: CPU budget 0.91 | resp/mdp-send 0.19 |
| 2 | unoptimized | 5 | 3.346e+05 (9.5%) | 3.35e+05 | 1 (1) | 1 / 1 | 5005 | 0.81 | none (highest: CPU budget 0.81) | resp/mdp-send 0.36 |
| 4 | unoptimized | 5 | 3.436e+05 (5.5%) | 3.44e+05 | 1 (1) | 1 / 1 | 6500 | 0.54 | none (highest: CPU budget 0.54) | resp/mdp-send 0.45 |
| 8 | unoptimized | 5 | 3.493e+05 (0.45%) | 3.49e+05 | 1 (1) | 1 / 1 | 7230 | 0.31 | none (highest: resp/mdp-send 0.51) | resp/peer-rx 0.43 |
| unrestricted | unoptimized | 5 | 3.41e+05 (5.5%) | 3.41e+05 | 1 (1) | 1 / 1 | 7395 | 0.077 | none (highest: resp/mdp-send 0.49) | resp/peer-rx 0.44 |

Read as: **framed TCP and raw UDP stop growing at 2 CPUs** (framed TCP request/response 95.6 thousand at 1 CPU, 143 at 2, 150 at 8 and unrestricted; raw UDP 102, 190, 190), framed TCP's one thread then 0.76 to 0.79 busy, the raw UDP requester's 0.89 (saturated: it is the CPU limit of the baseline at 190 thousand). **The library's request/response rate falls with more CPUs**: 37.9 thousand at 1 CPU, 31.5 at 2, 28.4 at 4, 30.1 at 8, 30.2 unrestricted
(round trip p50 1.18 ms at 1 CPU, 2.6 ms from 4): with the budget at 0.70 at 1 CPU and 0.11 at 8, no thread above 0.2 busy at any count, the rate is a latency (the 1 ms sender loop and the confirmation timing on threads that wake across cores), not CPU; with one CPU the wake-ups are on the same core. One-way: the library saturates **1 CPU** (budget 0.91: 189 thousand), is at 0.81 of 2 CPUs (335 thousand) and
**flat at 341 to 349 thousand from 2 to unrestricted CPUs with its threads at most 0.51 busy** (the responder's send thread; receive 0.37): a ceiling that is not the CPU of either thread, the same kind of reading as F-041. CPU per message rises with the CPUs given to the library (4.9 thousand ns at 1 CPU, 7.4 at 8); the baselines' hardly change (raw UDP 2.2 to 2.0, framed TCP 2.6 to 3.1).
**The two-thread model does not show a saturated sender or receiver thread on any row of this stage**: the saturated resources are the CPU budget at 1 CPU (library one-way 0.91; framed TCP 0.86 to 0.93; raw UDP request/response 0.90) and the baselines' single threads.

## 5. First saturated resource per configuration (exit criterion)

| configuration | first saturated resource (utilization) | what limits the rate otherwise |
| --- | --- | --- |
| library, 4 KiB request/response, 1 to 8 requesters, 16 open each | none (responder `peer-rx` 0.17 to 0.50) | latency of the loop: 16 open over a 1.3 to 1.6 ms round trip (F-008) |
| library, the same, 16 to 64 requesters | none: highest the responder's `peer-rx`, the test peer's verifier, 0.77 to 0.82 | not established; the library's threads at most 0.56 |
| `tcp_framed`, the same, 2 to 32 requesters | the responder's one thread, 0.85 to 0.87 | the baseline's own CPU: flat 114 thousand/s |
| library, 4 KiB request/response, N:N and 1:N (4 peers) | none (budget 0.30, 0.15; threads at most 0.13) | latency |
| library, one-way, N:1, 4 to 64 senders | none: responder send thread 0.5 to 0.7, receive 0.3 to 0.4 | not established; flat aggregate, unequal shares, kernel drops (F-041) |
| library, one-way, N:N (4 x 4) | none, the budget of 8 CPUs at 0.84 | the nearest to a CPU limit |
| library, one-way, 1 CPU | the CPU budget, 0.91 | CPU |
| library, one-way, 2 to unrestricted CPUs | none (threads at most 0.51, budget 0.81 at 2 CPUs) | not established; flat 335 to 349 thousand/s |
| `tcp_framed`, one-way N:1, 4 to 64 senders | the responder's one thread, 0.94 to 0.96 | its own CPU: flat 1.26 to 1.31 million/s to 32 senders (1.63 at 64) |
| `udp_mmsg`, one-way, 2 senders; request/response at 2 or more CPUs | the receiver 0.95; the requester 0.89 | its own CPU |

## 6. What the data says (orientation only; the peers and topologies on `balanced`, the cores on `performance`)

* **Scaling curves.** 4 KiB request/response against one responder: the library scales from 10.3 thousand/s (1 requester) to 117.8 thousand (16), 133.5 (32) and 182 (64, spread 21 %); framed TCP is flat at 114 thousand/s from 2 requesters (its responder's thread at 0.87) and reaches 150 thousand at 64 with $J$ = 0.76. The crossover is at about 16 requesters.
  One-way 1 KiB: the library is flat from 4 senders (233 to 321 thousand/s) with sharing falling to $J$ = 0.58 at 32; framed TCP 1.26 to 1.31 million/s; the library over framed TCP is 0.76 at 1 sender and 0.18 to 0.29 from 2 senders up.
* **Topologies.** 1:1, N:1, 1:N and N:N differ by the number of contexts the work is spread over: the library's request/response rate is 1.2, 3.9 and 4.6 times 1:1 at 1:N, N:1 and N:N (equal shares throughout); one-way 1.8 (1:N) and 3.6 (N:N) times, N:1 not at all. The baselines have only 1:1 and N:1 (F-039).
* **Fairness.** Equal for the library request/response up to 32 requesters ($J \geq$ 0.998), and for the one-way up to 2 senders only; below 0.9 from 8 senders one-way. Framed TCP is equal to 32 and not at 64 senders in both patterns ($J$ 0.76 and 0.87).
* **Peer table and confirmation state:** one peer per speaker; the pending-confirmation gauge follows about 6 s of traffic whatever the peers; evictions work on silence (probe). **Eviction behaviour under load, and a peer that returns, are not tested.**
* **CPU per message versus peers:** the library's request/response cost falls from 79 thousand ns at 1 requester to 36 thousand at 16 (the fixed costs shared over more traffic) and rises to 45 thousand at 64; framed TCP's rises slowly from 16.3 to 19.4 thousand.
* **The two-thread model:** no row saturates the library's send thread or its receive thread (the highest of either is 0.7); the flat ceilings are reached with those threads below 0.7 busy (one-way) or with the verifying application thread near 0.8 (request/response at 16 and more): the limit of the model is found in something other than the two threads' CPU, which S8 is to name.
* **Not tested:** the 1:N and N:N rows of the baselines (F-039); raw UDP one-way at more than 2 senders (F-040); the library at 64 senders but one run (F-029); **N independent pairs, each pinned to its own cores (lanes, W-11)**: no sweep and the runner pins every process of a run to one shared set, so the N:N rows here are a mesh sharing 8 CPUs and not lanes (needs a planner topology: O-113);
  netem or netns rows (environment not confirmed, O-067); the results on the `performance` profile.

## 7. Found, filed

* **F-039**: the baselines take one destination, so no baseline at 1:N and N:N (`tools/witnesses/F-039`).
* **F-040**: raw UDP one-way with several senders never ends; a failed run holds the runner for minutes (`tools/witnesses/F-040`).
* **F-041**: one-way from many senders: flat aggregate, unequal shares, kernel drops, threads below 0.7 busy (`tools/witnesses/F-041`).
* **F-029** seen again at 64 senders (the more processes, the likelier one reads above its peak).
* Seen again: F-008 (the 1 ms loop in the low-count request/response rows), F-007 (not exercised), W-1, W-7.

## 8. Not run

| row | why | command |
| --- | --- | --- |
| baselines at 1:N and N:N (`reqresp_topology`, `topology_iops`) | F-039 | none until the baselines fan out |
| `udp_mmsg` one-way at 4 or more senders (more than one repeat) | F-040: each failed run costs minutes | `python3 tools/bench/run.py peers_iops --only variant=udp_mmsg` |
| the library at 64 senders, the other 4 repeats | F-029 (65 processes) | `python3 tools/bench/run.py peers_iops --only variant=unoptimized --only value=64` (failed runs are taken again) |
| cores rows on the `balanced` profile | S1's are on `performance`; not retaken (O-113) | `python3 tools/bench/run.py reqresp_cores ; python3 tools/bench/run.py cores_iops` after moving S1's runs aside |
| N pairs side by side, each pinned to its own cores (lanes, W-11) | no sweep; the planner pins every process of a run to one shared set | not run (O-113) |
| anything over netem or netns | environment not confirmed (O-067) | after the owner's cycle |
| the results on the `performance` profile | the host is on `balanced` | the commands above, and the report without `--orientation`, after the owner's switch |

## For the next stages

* S7: eviction under load and a returning peer are the open parts of "peer lifecycle"; the probe is a start.
* S8: profile candidates: the library's one-way N:1 (F-041: receiver threads below 0.7 busy and a flat aggregate; the kernel drops), the one-way ceiling at 2 or more CPUs (0.51 busy), the 6 s retention of the pending confirmations (the resident size), the request/response rate falling with more CPUs (latency across cores).
* The library's request/response curve and the crossover (about 16 requesters) are to be retaken on `performance`.
