# P4-S5 results: latency-throughput curves, open-loop

State: **orientation only, profile=balanced, governor=powersave** (AC on). Read at the start of the stage and sampled every 20 s until the end
(277 samples, all `balanced`, all `ac=1`; each of the 285 runs taken also records it in its own fingerprint: `balanced`, mains on, none with a dirty tree): the profile was `balanced` for the whole stage, so **no table row pools
runs of different profiles**. The earlier stages' pages say `performance`; the library's calibrated closed-loop rate on this page (34.5 thousand requests/s) is therefore not the 28.7 thousand of S1
and the two are not set side by side: the 100 % of every row below is this page's own calibration, taken in the same state. Nothing was changed on the host. Every number on this page is orientation only.

Tables per sweep: `results/<sweep>.md` and `.csv` (per row: build commit, sweep file, repeats, range, IQR, spread, fingerprint, eligibility, runs left out and why), written by
`python3 tools/bench/report.py runs --out results --orientation` (`--check` re-derives them byte for byte from the git-ignored `runs/`). The columns the report does not carry (corrected percentiles,
offered rate, queue and memory peaks, lag, drain, failed verdicts, knee, jain index) are `python3 tools/bench/overload.py runs <sweep>` (new in this stage: `tools/bench/overload.py`, held by `tests/bench/test_overload_tools.py`),
the stalls `python3 tools/bench/stalls.py runs <sweep>` (`--peer resp` for one-way messages: new), the datagrams and confirmation bytes `python3 tools/bench/extras.py runs <sweep>`. Sweeps at their own spec (no `--quick`): 5 repeats of 10 s, warm-up 2 s,
4 CPUs (2, 4, 6, 8; the fairness sweep 8), loopback, release build `tools/bench_build.sh`. Noise bound of the classes: `results/noise.json` (`reqresp` 6 %, `iops` 6 %). **No row is "eligible"**: the label is the governor's, as in S3; every verdict of every counted run
holds except where a table says otherwise, so the receiver rates are goodput in the sense of Q-003 for the library and framed TCP and wire rate for the raw UDP and iperf2.

## What was taken

| sweep | variants | runs taken | in the report | left out, and why |
| --- | --- | --- | --- | --- |
| `reqresp_offered_load` (4 KiB request/response, 64 open, load 10, 25, 50, 75, 90, 100 % of the calibrated rate and overload = 150 %) | library, `tcp_framed`, `udp_mmsg` | 105 | 105 | none |
| `offered_load_iops` (one-way 1 KiB, the same loads) | library, `tcp_framed`, `udp_mmsg`, iperf2 UDP | 140 | 103 | 35 iperf2 runs (`collector_missing`, wire rate, never eligible: listed with the rates below, not in the report's medians), 2 `tcp_framed` runs at 10 % (`collector_missing`) |
| `reqresp_fairness_overload` (new, O-111: 2, 4, 8, 16 requesters on one responder, 16 open each, each offered 150 % of its own calibrated rate) | library, `tcp_framed` | 40 + 20 taken again | 40 | the first 20 `tcp_framed` runs failed their verdicts: F-036 (fixed, below), moved out of `runs/` |

Commits of the runs: the library's rows and the single-requester baselines' rows `7c9e522b2f33`; the fairness sweep's `tcp_framed` rows `76411468b837` (after the fix of F-036; `git diff 7c9e522 7641146 -- src include` is empty: the library and `mdp_peer` are the same program).
The sweep file `reqresp_fairness_overload.toml` and `overload.py` were committed (`ee899cd`) after the library rows had been taken and are in the tree of the later commit only; the runs' tree was clean (no `dirty_tree`).

Commands (the runner skips complete runs):

```
python3 tools/bench/run.py reqresp_offered_load ; python3 tools/bench/run.py offered_load_iops
python3 tools/bench/run.py reqresp_fairness_overload
python3 tools/bench/report.py runs --out results --orientation
python3 tools/bench/ceilings.py runs reqresp_offered_load offered_load_iops --calibration      # the 100 % of every row
```

Calibrated 100 % (median of the 7 calibrations of each sweep, range over median in brackets): `reqresp` library 34 497 (2.8 %), `tcp_framed` 93 002 (8.8 %), `udp_mmsg` 130 258 (4.8 %) requests/s; one-way 1 KiB library 242 879 (12.7 %),
`tcp_framed` 332 447 (2.4 %), `udp_mmsg` 490 192 (1.7 %), iperf2 UDP 613 319 (0.3 %) messages/s. Each run's own reference is in its `bench.json`; the offered rate of a row is the median of its runs'.

Pinned parameters of the library's rows (read from the runs' `library_config`): `checksum=off`, `max_enqueued_packets=65536`, `max_confirmation_delay=10ms`, 16 MiB socket buffers asked (4 MiB granted), 4 KiB blocks for the request/response rows and 1 KiB for the one-way rows,
`packet_retransmission_timeout=200ms`; loss 0 %. In open loop `mdp_peer` sends each message at its scheduled time and measures from that **intended** time (`rtt_intended_*`: a request that waited behind a saturated sender counts its wait); the baselines measure from the actual send (F-038).

## 0. The primary workload: 4 KiB request/response, 64 open (Q-013)

### Library (`reqresp_offered_load`, `unoptimized`)

Achieved rate is the median of 5 repeats (spread: range over median, in brackets); percentiles are the histogram's buckets (steps of about 12 %), `max` is exact. "Corrected" is from the intended send time; "send-time"
from the actual send. `pending peak` is the most messages in the library's send queue, `lag max` the sender's largest delay behind its schedule. Command: `python3 tools/bench/overload.py runs reqresp_offered_load --variants unoptimized`.

| offered load % | offered /s | achieved /s (spread) | achieved / offered | corrected p50 / p99 / p99.9 / max ms | send-time p99 ms | lag max ms | pending peak | rss peak req / resp MiB | drain s |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| 10 | 3463 | 3462 (0.0 %) | 1 | 1.57 / 2.36 / 2.36 / 3.89 | 2.36 | 0.748 | 8 | 14.2 / 14.2 | 0.504 |
| 25 | 8624 | 8624 (0.0 %) | 1 | 1.57 / 2.36 / 2.62 / 3.52 | 2.36 | 1.27 | 19 | 18.5 / 18.4 | 0.505 |
| 50 | 17141 | 17142 (0.0 %) | 1 | 1.7 / 2.62 / 2.62 / 4.33 | 2.62 | 2.11 | 38 | 25.3 / 25.2 | 0.505 |
| 75 | 25652 | 25650 (0.0 %) | 1 | 1.84 / 2.62 / 3.93 / 5.09 | 2.62 | 2.67 | 49 | 32 / 32 | 0.506 |
| 90 | 31162 | 31158 (0.1 %) | 1 | 5.77 / 29.4 / 33.3 / 33.3 | 2.88 | 31.3 | 62 | 36.4 / 36.2 | 0.505 |
| 100 | 33868 | 32648 (1.6 %) | 0.964 | 168 / 360 / 360 / 360 | 2.88 | 358 | 63 | 37.9 / 37.7 | 0.505 |
| overload (150) | 52261 | 32364 (2.0 %) | 0.619 | 3221 / 6095 / 6095 / 6095 | 2.88 | 6093 | 64 | 37.8 / 37.5 | 0.506 |

Knee (`overload.py`: the first point where the achieved rate is below 0.97 of the offered or the corrected p99 is above 3 times that of the lowest load): **the library at 90 % of its closed-loop rate** (corrected p99 29.4 ms, 12 times the 10 % row's).

### Baselines against the same loads

Their latency is from the actual send (F-038: no corrected figure exists for them), so it does not grow past the knee; their knee is read from the achieved rate. At this page's calibrations the library is 0.37 of framed TCP and 0.26 of raw UDP (S3, profile `performance`: 0.20 against framed TCP): against S1's calibrations the library's closed-loop rate is 1.20 times, framed TCP's 0.63 and raw UDP's 0.68 times
(the state differs; the cause is not examined), so ratios between variants are not carried across pages. `python3 tools/bench/overload.py runs reqresp_offered_load --variants tcp_framed,udp_mmsg`.

| offered load % | tcp_framed achieved /s (spread) | ach / off | send-time p50 / p99 / p99.9 ms | udp_mmsg achieved /s (spread) | ach / off | send-time p50 / p99 / p99.9 ms |
| --- | --- | --- | --- | --- | --- | --- |
| 10 | 9229 (0.0 %) | 1 | 0.0184 / 0.0246 / 0.147 | 13040 (0.0 %) | 1 | 0.0184 / 0.0205 / 0.123 |
| 25 | 23419 (0.0 %) | 1 | 0.0184 / 0.0225 / 0.164 | 32564 (0.0 %) | 1 | 0.0184 / 0.0225 / 0.147 |
| 50 | 45089 (0.0 %) | 1 | 0.0184 / 0.0225 / 0.164 | 63928 (0.0 %) | 1 | 0.0225 / 0.0246 / 0.131 |
| 75 | 69752 (0.0 %) | 1 | 0.0225 / 0.0246 / 0.213 | 93278 (0.0 %) | 1 | 0.0184 / 0.0205 / 0.0819 |
| 90 | 78358 (0.0 %) | 1 | 0.0205 / 0.0328 / 0.328 | 117550 (0.3 %) | 1 | 0.0287 / 0.164 / 0.59 |
| 100 | 93861 (4.1 %) | 0.996 | 0.106 / 0.59 / 0.852 | 130635 (4.3 %) | 1 | 0.229 / 0.459 / 0.524 |
| overload (150) | 92281 (3.3 %) | 0.646 | 0.426 / 0.786 / 0.852 | 130974 (2.2 %) | 0.687 | 0.426 / 0.492 / 0.59 |

Knee: `tcp_framed` and `udp_mmsg` at overload (they follow the offered rate to their ceiling at 100 %: 0.996 and 1.0 of it, and stay there at 150 %: 0.65 and 0.69).

Stalls (`python3 tools/bench/stalls.py runs reqresp_offered_load`): no sample of 100 ms without a completed request at any load of any variant; the lowest sample over the median is 98 % up to 75 %, 87 % at 90 %, 83 % at 100 % and 85 % at overload for the library
(`tcp_framed` 70 % at 100 % and overload, `udp_mmsg` 99 %).

## 1. One-way 1 KiB messages (`offered_load_iops`)

Library, corrected figure = from the intended send time to the library's confirmation (the one-way time itself is stamped at the actual send, so it is not corrected). `python3 tools/bench/overload.py runs offered_load_iops --variants unoptimized`.

| offered load % | offered /s | achieved /s (spread) | ach / off | corrected (to confirmation) p50 / p99 / p99.9 / max ms | one-way (send stamp) p50 / p99 ms | lag max ms | late sends | queue-full retries | pending peak | rss peak req / resp MiB | drain s |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| 10 | 21847 | 21847 (0.0 %) | 1 | 1.05 / 2.36 / 2.36 / 4.36 | 0.655 / 1.31 | 1.34 | 9 | 0 | 46 | 7.91 / 24.2 | 0.505 |
| 25 | 60720 | 60719 (0.0 %) | 1 | 1.44 / 2.36 / 2.88 / 3.54 | 0.721 / 1.31 | 1.1 | 8 | 0 | 136 | 8.21 / 54.8 | 0.505 |
| 50 | 121582 | 121582 (0.0 %) | 1 | 1.44 / 3.15 / 4.19 / 7.09 | 0.786 / 2.36 | 1.82 | 184 | 0 | 529 | 8.8 / 102 | 0.505 |
| 75 | 187070 | 187063 (0.0 %) | 1 | 1.7 / 4.72 / 5.77 / 7.7 | 0.852 / 3.41 | 2.09 | 690 | 0 | 1114 | 9.76 / 154 | 0.506 |
| 90 | 218794 | 218790 (0.0 %) | 1 | 1.97 / 5.77 / 8.39 / 11.8 | 0.983 / 4.72 | 2.45 | 2623 | 0 | 1872 | 11 / 178 | 0.505 |
| 100 | 238705 | 238702 (0.0 %) | 1 | 2.36 / 5.77 / 7.34 / 9.39 | 1.18 / 5.24 | 2.43 | 2579 | 0 | 1865 | 10.9 / 194 | 0.505 |
| overload (150) | 353511 | 142959 (17.6 %) | 0.404 | 5906 / 12760 / 12760 / 12760 | 671 / 1611 | 11904 | 2915974 | 49855424 | 34090 | 131 / 189 | 1.33 |

Knee: the library at overload only (up to 100 % the achieved rate follows the offered and the corrected p99 is 5.8 ms, 2.4 times the 10 % row's). Baselines (one-way time by the sender's stamp; iperf2 has none; its rate is the receiver's wire rate):

| offered load % | tcp_framed achieved /s (spread) | ach / off | one-way p50 / p99 / p99.9 ms | udp_mmsg achieved /s (spread) | ach / off | one-way p50 / p99 / p99.9 ms | iperf_udp achieved /s (spread) | ach / off | one-way p50 / p99 / p99.9 ms |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| 10 | 33005 (0.0 %) | 1 | 0.00717 / 0.00921 / 0.0901 | 49019 (0.0 %) | 1 | 0.00563 / 0.00717 / 0.0819 | 61238 (-) | 1 | - / - / - |
| 25 | 82984 (0.0 %) | 1 | 0.00717 / 0.00921 / 0.0369 | 124198 (0.0 %) | 1 | 0.00563 / 0.00666 / 0.0225 | 153399 (-) | 1 | - / - / - |
| 50 | 164116 (0.0 %) | 1 | 0.00717 / 0.0102 / 0.0133 | 244156 (0.0 %) | 1 | 0.00563 / 0.00717 / 0.0184 | 306068 (-) | 1 | - / - / - |
| 75 | 252033 (0.0 %) | 1 | 0.00614 / 0.0102 / 0.0113 | 370285 (0.0 %) | 1 | 0.00461 / 0.00768 / 0.0369 | 459427 (-) | 1 | - / - / - |
| 90 | 299202 (0.0 %) | 1 | 0.00563 / 0.0102 / 0.0113 | 439986 (0.0 %) | 1 | 0.0102 / 0.0184 / 0.0737 | 552006 (-) | 1 | - / - / - |
| 100 | 330418 (1.6 %) | 0.985 | 0.00614 / 0.0102 / 0.0133 | 488270 (0.8 %) | 1 | 0.0369 / 0.0492 / 0.18 | 613216 (-) | 0.999 | - / - / - |
| overload (150) | 331081 (1.4 %) | 0.656 | 0.00614 / 0.0102 / 0.0133 | 491535 (0.8 %) | 0.664 | 0.041 / 0.0492 / 0.147 | 614118 (-) | 0.668 | - / - / - |

The baselines' knee is at overload as well: they hold their rate (framed TCP 331 thousand, raw UDP 492 thousand, iperf2 614 thousand messages/s, all 0.66 of 150 %). The library does not (F-037, below).
Stalls (`python3 tools/bench/stalls.py runs offered_load_iops --peer resp`): none to 100 % for any variant (the library's lowest sample is 98 % of the median); at overload the library has stalled samples in 16.7 % of the series and the longest quiet stretch is 404 ms (the baselines none).

## 2. Overload behaviour (150 % of the closed-loop rate)

Medians of 5 repeats. `python3 tools/bench/overload.py runs reqresp_offered_load offered_load_iops`.

Request/response:

| variant | offered /s | achieved /s | ach / off | lag max s | late sends | queue-full retries | rx_queue_full | requests timed out | pending peak | rss peak req / resp MiB | drain s (drained) | verdicts failed |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| unoptimized | 52261 | 32364 | 0.619 | 6.09 | 522551 | 0 | 0 | 0 | 64 | 37.8 / 37.5 | 0.506 (5 of 5) | none |
| tcp_framed | 142904 | 92281 | 0.646 | 0 | 0 | 0 | 0 | 0 | - | 5.52 / 5.78 | 0.000291 (5 of 5) | none |
| udp_mmsg | 190548 | 130974 | 0.687 | 0 | 0 | 0 | 0 | 0 | - | 7.99 / 5.77 | 0.00021 (5 of 5) | none |

One-way 1 KiB:

| variant | offered /s | achieved /s | ach / off | lag max s | late sends | queue-full retries | rx_queue_full | requests timed out | pending peak | rss peak req / resp MiB | drain s (drained) | verdicts failed |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| unoptimized | 353511 | 142959 | 0.404 | 11.9 | 2915974 | 49855424 | 0 | 0 | 34090 | 131 / 189 | 1.33 (5 of 5) | none |
| tcp_framed | 504475 | 331081 | 0.656 | 0 | 0 | 0 | 0 | 0 | - | 5.56 / 5.58 | 6.14e-05 (5 of 5) | none |
| udp_mmsg | 739927 | 491535 | 0.664 | 0 | 0 | 0 | 0 | 0 | - | 5.69 / 5.68 | 4.14e-05 (5 of 5) | none |
| iperf_udp | 919978 | 614118 | 0.668 | 0 | 0 | 0 | 0 | 0 | - | - / - | 0 (5 of 5) | none |

* **Queue growth.** Request/response: the library's own queue stays at the open-request cap (64: the generator holds at most 64 requests in flight); the backlog is in the schedule, not in memory: the sender is 6.1 s behind at the end of a 10 s run, which the corrected percentiles carry
  (p50 3.2 s), while the send-time percentiles do not move (p99 2.6 to 2.9 ms at every load from 50 % up). One-way: there is no cap and the queue fills to 34 000 messages (of the 65 536-packet bound); the sender is 11.9 s behind.
* **`queue_full` and rx-queue-full.** Request/response: no retry of a full send queue and no receive-queue refusal at any load. One-way: 49.9 million retries of a full send queue in the run (none up to 100 %), receive-queue refusals none.
* **Memory (bounded-memory verdict).** Holds in all 90 library runs of the stage (35 + 35 + 20): at overload the resident size peaks at 37.8 MiB (request/response; 14.2 at 10 %) and 131 / 189 MiB (one-way sender / responder; 7.9 / 24 at 10 %); it grows with the load to a plateau and not with the time of the run.
* **Goodput under overload.** Request/response holds 0.94 of the closed-loop rate (32.4 against 34.5 thousand/s); one-way falls to 0.60 of it (143 against 239 thousand at 100 %, a spread of 17.6 % over the repeats): the generator spins on the full queue and a sixth of the data datagrams are sent again: **F-037**.
* **Recovery after overload ends.** What can be read: after the generation stops, every library run drained (all 90), the gauges are zero and `eventual_completion` holds; the drain takes 0.5 s for request/response (the same as at 10 %) and 1.3 s for one-way. A step-down (overload, then a lower load, in one run) has
  no driver in `mdp_peer`: **not tested** (O-111).
* **Baselines.** No queue, no stall, no refusal, memory 5 to 8 MiB at every load; they hold their ceiling at 150 % (0.65 to 0.69 of the offered, as 1/1.5), and cannot show queueing latency (F-038).

## 3. Per-peer fairness (`reqresp_fairness_overload`)

N requesters on one responder, each keeping 16 requests open and offered 150 % of its own calibrated closed-loop rate (the runner calibrates each point). The index is
$J = (\sum x_i)^2 / (n \sum x_i^2)$ over the requesters' own rates (1 is equal, $1/n$ is one source takes all) and over the responder's verified counts per source. Library rows commit `7c9e522b2f33`, framed TCP rows `76411468b837` (F-036).
`python3 tools/bench/overload.py runs reqresp_fairness_overload --fairness`.

| requesters | variant | achieved /s (spread) | jain of the sources' rates (lowest of 5) | jain of the responder's counts | smallest / largest source over the mean | corrected p50 / p99 ms | verdicts |
| --- | --- | --- | --- | --- | --- | --- | --- |
| 2 | unoptimized | 20205 (1.9 %) | 1.0000 (1.0000) | 1.0000 | 0.995 / 1.005 | 2953 / 5531 | all hold |
| 2 | tcp_framed | 114210 (2.2 %) | 1.0000 (1.0000) | 1.0000 | 1.000 / 1.000 | - (F-038) | all hold |
| 4 | unoptimized | 38521 (1.1 %) | 0.9999 (0.9999) | 1.0000 | 0.988 / 1.012 | 2684 / 5159 | all hold |
| 4 | tcp_framed | 113860 (0.9 %) | 1.0000 (1.0000) | 1.0000 | 0.998 / 1.002 | - (F-038) | all hold |
| 8 | unoptimized | 73371 (0.8 %) | 0.9997 (0.9997) | 1.0000 | 0.977 / 1.028 | 2684 / 5072 | all hold |
| 8 | tcp_framed | 113250 (0.6 %) | 1.0000 (0.9999) | 1.0000 | 0.996 / 1.014 | - (F-038) | all hold |
| 16 | unoptimized | 119076 (0.9 %) | 0.9989 (0.9988) | 1.0000 | 0.957 / 1.062 | 2953 / 5524 | all hold |
| 16 | tcp_framed | 113932 (0.8 %) | 0.9995 (0.9985) | 0.9997 | 0.984 / 1.071 | - (F-038) | all hold |

Read as: the library shares the responder equally at overload: J of the requesters' rates is 1.0000 at 2 requesters and 0.9989 at 16 (the lowest of 5 repeats 0.9988); the least-served source gets 0.957 and the most-served 1.062 of the mean at 16. The responder's counts agree (1.0000). The same holds for framed TCP (0.9995
at 16). Note what this tests: every requester is capped at 16 open requests, so no source can take more than its cap; a source with no cap (one-way) or with a different size is not tested here (S6 has the topologies, the heterogeneous rows need `tc netem`).
The aggregate of the library rises with the requesters (20.2 to 119 thousand/s from 2 to 16), framed TCP's is flat at 113 thousand/s; neither is examined here.

## 4. What the data says (orientation only, profile=balanced)

* **The library's request/response curve is flat and then falls off a cliff at 90 % of its own ceiling.** Corrected p50 1.6 to 1.8 ms and p99 2.4 to 2.6 ms from 10 to 75 % of the closed-loop rate; at 90 % p99 is 29 ms (the sender runs up to 31 ms behind its schedule in bursts although
  the mean rate is met); at 100 % the rate falls 3.6 % short and the corrected p50 is 168 ms and growing; at 150 % it is seconds. The low-load floor (1.6 ms where framed TCP has 0.02 ms) is of the size of F-008's 1 ms sender sleep plus the confirmation timing; it is not separated here.
* **Saturation is orderly in request/response and not in one-way.** Request/response at overload: goodput 0.94 of the closed-loop rate, nothing refused, memory flat, no stall, drain 0.5 s. One-way at overload: goodput 0.60 of the closed-loop rate, 16.7 % of the series stalled, 17 % of the data datagrams sent again, 50 million busy retries (F-037; cause not established).
* **The baselines are straight lines up to their ceilings** (framed TCP 93 thousand, raw UDP 130 thousand requests/s; 330 and 488 thousand one-way messages/s) and flat at overload; they have no corrected latency, so nothing is said about their latency past the knee (F-038).
* **Fairness at overload** (N up to 16, every source capped): equal for the library (J at least 0.9988) and framed TCP.
* **Not tested**: a step-down of the load; fairness between unequal sources (a source without a cap, different sizes); loss or round trip time with the offered load (the rows of S4's environment limits stand: the open-loop rows are at 0 % loss because under loss the rate reads the 200 ms timeout); anything on `tc netem`; the library's knee on the `performance` profile.

## 5. Found, filed, fixed

* **F-036** (fixed here): the baselines' responders numbered their responses in one sequence for all requesters and took the last requester's report: with two or more requesters every requester's `unique_delivery` and the responder's `loss_accounting` failed. Found by the first 20 `tcp_framed` rows of the fairness sweep. The fix (one stream per requester, reports added) is in `tools/bench/` with a regression test (`two_requesters`, `meson test -C build bench`: 12 checks failed before, none after).
  The single-requester rows of S2 to S5 are the same computation; the closed-loop calibration after the fix, one take: `tcp_framed` 91.8 thousand against 87.1 to 95.3 thousand (7 calibrations before), `udp_mmsg` 130.3 against 124.4 to 130.6 thousand (`python3 tools/bench/run.py reqresp_offered_load --runs-dir /tmp/inv --only variant=udp_mmsg,tcp_framed --only value=100`, then `python3 tools/bench/ceilings.py /tmp/inv reqresp_offered_load --calibration`).
  S6's N:1 rows with the baselines (`reqresp_incast`, `reqresp_topology`) must be taken from this commit on.
* **F-037** (open): one-way overload goodput 0.60 of the closed-loop rate (`tools/witnesses/F-037`).
* **F-038** (open): the baselines record no corrected latency or schedule lag in open loop (`tools/witnesses/F-038`).
* Seen again: F-008 (the 1 ms sender loop, the low-load floor), W-1 (the 64-open cap and the 65 536 bound hold the sender; the backlog is the schedule's).

## 6. Not run

| row | why | command |
| --- | --- | --- |
| open-loop rows under loss or a round trip time (the library's 200 ms timeout reads, not the data path) | no sweep: single-parameter sweeps only (R-3); netem rows need the owner's cycle (O-067) | `python3 tools/bench/run.py reqresp_loss_netns` after the cycle |
| a step-down of the load (overload then lower) | no driver in `mdp_peer` (O-111) | not tested |
| fairness between unequal sources | no sweep | not tested |
| iperf2 in the report's medians | `collector_missing`, wire rate | its rates are in the table above from `overload.py` |
| the results on the `performance` profile | the host is on `balanced` | `python3 tools/bench/run.py reqresp_offered_load offered_load_iops` and the report without `--orientation`, after the owner switches the profile |

## For the next stage

* S6: the framed TCP and raw UDP responders with several requesters are right only from commit `7641146` (F-036); `reqresp_incast` and `reqresp_topology` are not yet taken. The library's one requester caps at 34 thousand requests/s on 4 CPUs and scales with requesters (119 thousand at 16 on 8 CPUs).
* S8: F-037's point (`offered_load_iops`, `unoptimized`, overload) is a profile candidate: the generator's spin, the retransmissions of late confirmations, and the 34 000-message queue.
* Sweeps taken on the `balanced` profile are a baseline of orientation only; the rows of this page are to be retaken after the owner's switch to `performance`.
