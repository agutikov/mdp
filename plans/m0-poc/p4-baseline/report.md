# P4 report: the unoptimized baseline (S1 to S9, taken by hand)

What MDP as P1 left it (`unoptimized`) does against framed TCP, raw UDP and iperf2 on this host, where it is limited, and how every number is re-taken.
This is the **manual baseline**: the automated suite of R-27 (S10 to S14) re-creates it, and the owner's comparison of the suite's output with the rows named here (section 4) is the check of the suite (O-120). **The command that regenerates all of it is `./run_benchmarks.sh all --reference 5ad1091fd181949ea313d01b187d5c60195a03c4`** (a new data directory under `runs/`, git-ignored, whose `report/report.md` is the suite's generated report; `./run_benchmarks.sh report <directory>` writes it again; the guide: [../../../tools/bench/README.md](../../../tools/bench/README.md), "The benchmark suite"); this page itself is written by hand and stays as the baseline's account.
The report maps and decides nothing: the tables are in [../../../results/](../../../results/README.md), the analysis of each stage is on its page, and every row below
carries the command that re-takes it. **Status: written; the owner accepts or revises it** (exit criterion of S9; nothing here is claimed accepted).

## 0. The state of every number

**Every number of P4 is "orientation only, profile=\<x\>, governor=powersave".** The runner (and the validation, F-028) call a host a result only with mains power, the platform
profile `performance` **and** the governor `performance` on the run's CPUs; here the governor is `powersave` in every run (`intel_pstate` active, energy preference `performance`,
turbo on: [../../../results/env.md](../../../results/env.md) section 1), so no row is "eligible" and the report was always run with `--orientation` (O-100). The profile differs by stage:

| Stage | Page | Profile (AC on) | Tables (`results/`) | Library commit(s) of the runs |
| --- | --- | --- | --- | --- |
| S1 environment, noise | [s1-results.md](s1-results.md), [env.md](../../../results/env.md) | **performance** | `msgsize_iops`, `msgsize_bulk`, `cores_iops`, `reqresp_cores`, `noise.json` | `a1763310baf1`, `382614a50500` |
| S2 raw baselines | [s2-results.md](s2-results.md) | **performance** | `msgsize_iops`, `msgsize_bulk`, `msgsize_bulk_large`, `tcp_buffer_iops` | `a1763310baf1`, `9ce03a2ba656` |
| S3 size and MTU | [s3-results.md](s3-results.md) | **performance** | `reqresp_outstanding_mtu1500`, `_mtu9000`, `reqresp_write_outstanding`, `reqresp_read_outstanding`, `reqresp_size`, `reqresp_size_boundary`, `msgsize_*`, `blocksize_*` | `c473e7a49c9a`, `213877bb54f7`, `975e2ede86c4` |
| S4 loss | [s4-results.md](s4-results.md) | **performance** (battery runs set aside) | `reqresp_loss`, `reqresp_burst_loss`, `reqresp_mixed_*`, `loss_wide`, `loss_wide_shim` | `a0411596e25e` |
| S5 load curves | [s5-results.md](s5-results.md) | balanced | `reqresp_offered_load`, `offered_load_iops`, `reqresp_fairness_overload` | `7c9e522b2f33`, `76411468b837` |
| S6 scalability | [s6-results.md](s6-results.md) | balanced (its cores rows: S1's, performance) | `reqresp_incast`, `reqresp_topology`, `topology_iops`, `peers_iops` | `484319daabbc` |
| S7 recovery | [s7-results.md](s7-results.md) | balanced | `reqresp_recovery_burst`, `reqresp_outage`, `reqresp_hold_message`, `reqresp_duplication`, `reqresp_reordering`, `reqresp_peer_restart`, `peer_restart_oneway` | `31f4656352b6`, `8996c066b62e` |
| S8 profiles | [s8-results.md](s8-results.md), [bottlenecks.md](bottlenecks.md) | balanced | `results/profiles/<job>/` | the same library (section 2) |
| S9 | this page | balanced | `pattern_oneway` (the one ready sweep S1 to S8 had not run) | `5ad1091fd181` |

Rules that follow, and are kept on every page: **no row pools two profiles** (the S6 cores rows are read inside their own state); **ratios between pages are not carried** (the library's
closed-loop rate is 28.7 thousand requests/s on S1's calibration and 34.5 thousand on S5's: the states differ); a run with a dirty tree, a noisy neighbour or a missing collector is
left out of the tables and listed on its sweep's page. Environment fingerprint of every run: Intel Core i9-14900HX (32 logical CPUs; the default budget is CPUs 2,4,6,8: four performance cores, one hardware thread each),
Linux 7.3.4-3-MANJARO, loopback MTU 65536, GCC 16.2.1 `-O3` release (`tools/bench_build.sh`), iperf 2.2.1; the whole listing with the command of each line:
[../../../results/env.md](../../../results/env.md) sections 1 to 4. The noise bound (`results/noise.json`; method in env.md section 7): `reqresp` 6 %, `iops` 6 %, `bulk` 5 %: a ratio inside it is not told from noise.

## 1. What was found, in short (orientation only; each line is a row of section 4 or a finding)

* **Primary workload (4 KiB request/response, Q-013).** The library reaches 143 thousand requests/s from 1024 open requests (0.92 of framed TCP) with a p99.9 of 10 ms (BL-1, BL-2) and is **latency-bound below**: 28.7 thousand at 64 open (0.20 of framed TCP, BL-3), 735 at one open with a round trip of 1.18 ms against 0.014 (BL-4). The cause is the send thread's 1 ms idle sleep (B-1, F-008): with 20 microseconds in a scratch build, 6.5 thousand at one open and 81.8 thousand at 64 (BL-12).
* **Against framed TCP at 0 % loss** the library is below in three of four classes (one-way small 0.69 to 0.77, request/response at 64 open 0.20, bulk with 1 KiB blocks 0.41; its CPU per message 2.0 to 2.3 times) and at the bound with 4 and 8 KiB blocks (0.94 to 0.99); it is ahead only for 64 KiB request/response (1.19) and from 32 requesters on one responder (1.14, 1.21; the crossover is near 16).
* **Loss.** One lost datagram costs a fixed 200 ms (the timer is fixed and doubles, W-2): 0.87, 0.38 and 0.094 of the loss-free rate at 0.1, 1 and 5 % (BL-7), the median round trip untouched, p99 one timeout. A 20 ms timer gives 2.5 times at 1 % loss (B-2, a probe, not a proposal). One-way runs do not end from 50 % loss (F-034).
* **Recovery** is the timer's and nothing else (BL-11): a burst costs the hit requests 202 ms, an outage of 5 s ends 6.2 s in, a request held 10 s stops the whole loop for 5.7 s once 65 536 ids are past it (W-1, F-043); duplication to 10 % and reordering to 25 % within 5 ms cost nothing the protocol cannot absorb; a restarted responder is recognised in 20 ms (one-way), the request/response test peer never resumes (F-042).
* **Scaling.** The library's aggregate grows with requesters (10.3 thousand at 1, 117.8 at 16, 182 at 64) and is flat one-way from 4 senders with unequal shares (jain 0.58 at 32, F-041); no library thread is saturated on any row: the limits are the sleep (B-1), the responder's confirmation schedule (B-4: 96.5 % of its send thread in `receiver_window::poll`, `delivered_repeats` 1 gives 1.6 times) and the kernel's per-datagram path (B-3).
* **Large messages.** With 1 KiB blocks packet-rate bound (0.75 GB/s at 1 MiB, 0.41 of framed TCP; no number at 4 MiB, F-027); with 4 and 8 KiB blocks 1.6 to 1.8 GB/s, the harness's fill and check being the busiest thread.
* **Hypotheses** (section 5): H4 supported on the library's side (not against TCP) with two exceptions found; H5 supported for datagram batching, not tested for the library's engine; H1 not supported at 0 % loss on the classes tested, the loss and round trip rows not tested; H3 and H8 partly; the rest not tested.

## 2. Baseline build ids (the P5 reference)

[../../../results/baseline-builds.md](../../../results/baseline-builds.md) lists the 13 commits the numbers of `results/` were taken on (from the run tables), the identity of `src/` and `include/` at each
(`git rev-parse <commit>:src`) and of the baselines' sources, and the reference commit. **`src/` and `include/` are one tree at all of them**, so every number is of one program:
the page says "identical", and `tools/baseline_builds.py --check` (a generator of the gate, `tools/generators.list`) fails if a commit enters `results/` whose library differs or the page is stale.
Checked here by `git diff` as well: `git diff --quiet <commit> HEAD -- src include` holds for each of the 13 commits, for `0224c51` (the profile jobs' build) and for `a97251c` (their publication), and `git diff --stat 5ad1091 HEAD -- src include` is empty.
The baselines (`tcp_framed`, `udp_mmsg`) changed once (F-036, commit `7641146`: a response stream per requester; rows with several requesters of the baselines are from that commit on). **Reference for P5: commit `5ad1091fd181949ea313d01b187d5c60195a03c4`**
(`git archive 5ad1091fd181 | tar -x -C DIR; tools/bench_build.sh`); the build is "unoptimized" in the sweep files. The local tag `mdp-unoptimized` names it (R-37; pushing it is the owner's).
P4a's refactor changes the starting build of P5 and re-takes the reference rows (O-105); these are the rows P5-S1 compares against.

## 3. Curves and tables (by reference; the primary workload first)

Each table is a committed file `results/<sweep>.md` (+ `.csv`, `.runs.csv` with one row per run, `.compare.csv`, plots in `results/plots/`); the report that writes them is
`python3 tools/bench/report.py runs --out results --orientation` (`--check` re-derives all 346 files byte for byte from the git-ignored `runs/`; section 8). Columns the report does not carry are read by the tool named in the "reader" column.

| Question | Tables and plots | Reader of the extra columns | Page, section |
| --- | --- | --- | --- |
| **Primary workload**: 4 KiB request/response, 1 to 4096 open, MTU 1500 and 9000 forms, read and write forms, size 64 B to 64 KiB, 4096 against 4160 | [reqresp_outstanding_mtu9000](../../../results/reqresp_outstanding_mtu9000.md), [_mtu1500](../../../results/reqresp_outstanding_mtu1500.md), [reqresp_read_outstanding](../../../results/reqresp_read_outstanding.md), [reqresp_write_outstanding](../../../results/reqresp_write_outstanding.md), [reqresp_size](../../../results/reqresp_size.md), [reqresp_size_boundary](../../../results/reqresp_size_boundary.md) | `tools/bench/extras.py` | [S3](s3-results.md) sections 0, 3 |
| the same under loss and burst loss; with a 64 or 256 MiB transfer beside it | [reqresp_loss](../../../results/reqresp_loss.md), [reqresp_burst_loss](../../../results/reqresp_burst_loss.md), [reqresp_mixed_loss](../../../results/reqresp_mixed_loss.md), [reqresp_mixed_transfer_64mib](../../../results/reqresp_mixed_transfer_64mib.md), [_256mib](../../../results/reqresp_mixed_transfer_256mib.md) | `extras.py`, `stalls.py` | [S4](s4-results.md) sections 0, 2 |
| open loop: offered load 10 % to overload, knee, queue growth, fairness at overload | [reqresp_offered_load](../../../results/reqresp_offered_load.md), [reqresp_fairness_overload](../../../results/reqresp_fairness_overload.md) | `overload.py`, `ceilings.py --calibration` | [S5](s5-results.md) sections 0, 2, 3 |
| N:1 incast, topologies, first saturated resource | [reqresp_incast](../../../results/reqresp_incast.md), [reqresp_topology](../../../results/reqresp_topology.md), [reqresp_cores](../../../results/reqresp_cores.md) | `scaling.py [--state]` | [S6](s6-results.md) sections 0, 1, 4, 5 |
| recovery: burst, outage, held request, duplication, reordering, restart | [reqresp_recovery_burst](../../../results/reqresp_recovery_burst.md), [reqresp_outage](../../../results/reqresp_outage.md), [reqresp_hold_message](../../../results/reqresp_hold_message.md), [reqresp_duplication](../../../results/reqresp_duplication.md), [reqresp_reordering](../../../results/reqresp_reordering.md), [reqresp_peer_restart](../../../results/reqresp_peer_restart.md) | `recovery.py` | [S7](s7-results.md) section 0 (expected against observed) |
| one-way small messages 64 B to 1 KiB, block size, pattern | [msgsize_iops](../../../results/msgsize_iops.md), [blocksize_iops](../../../results/blocksize_iops.md), [pattern_oneway](../../../results/pattern_oneway.md), [class-iops](../../../results/class-iops.md) | `extras.py`, `ceilings.py` | [S2](s2-results.md), [S3](s3-results.md) section 1 |
| large messages 1 MiB to 256 MiB, block size, reassembly bound | [msgsize_bulk](../../../results/msgsize_bulk.md), [msgsize_bulk_large](../../../results/msgsize_bulk_large.md), [msgsize_bulk_8k](../../../results/msgsize_bulk_8k.md), [blocksize_bulk](../../../results/blocksize_bulk.md), [class-bulk](../../../results/class-bulk.md) | `extras.py`, `ceilings.py` | [S3](s3-results.md) section 2 |
| one-way loss 0 to 90 %, filter and shim; load curves one-way; many senders; topologies one-way | [loss_wide](../../../results/loss_wide.md), [loss_wide_shim](../../../results/loss_wide_shim.md), [offered_load_iops](../../../results/offered_load_iops.md), [peers_iops](../../../results/peers_iops.md), [topology_iops](../../../results/topology_iops.md), [cores_iops](../../../results/cores_iops.md) | `extras.py`, `unfinished.py`, `overload.py`, `scaling.py` | [S4](s4-results.md) section 1, [S5](s5-results.md) section 1, [S6](s6-results.md) |
| raw ceilings: framed TCP read buffer, raw UDP, iperf2 | [tcp_buffer_iops](../../../results/tcp_buffer_iops.md), `msgsize_*` | `ceilings.py` | [S2](s2-results.md), [env.md](../../../results/env.md) section 5 |
| environment, noise bound, calibrated 100 % rates | [env.md](../../../results/env.md), [noise.json](../../../results/noise.json) | `noise.py`, `ceilings.py --calibration` | [S1](s1-results.md) |
| profiles: flame graphs, counters, allocation and system call counts, probes; the ranked list | `results/profiles/<job>/` (`summary.txt`, `*.svg`) | `profile.py rates` | [S8](s8-results.md), [bottlenecks.md](bottlenecks.md) |

## 4. The numbers to compare (BL-n: what the suite's report is compared with)

Medians of 5 repeats, spreads (range over median) in brackets where the page gives them; "perf" = orientation only, profile=performance, governor=powersave, "bal" = profile=balanced, governor=powersave.
Every value is a row of the page named; the command is the one that takes it (then `python3 tools/bench/report.py runs --out results --orientation`, and the reader where named).
Raw runs of the sweeps are read with the sweep's own spec; none was taken with `--quick`.

| Id | Quantity | Value | State | Command that re-takes it | Source |
| --- | --- | --- | --- | --- | --- |
| BL-1 | library, 4 KiB request/response, 9000 form, 1024 open: requests/s (spread), p50 / p99 / p99.9 ms, CPU per request | 143 666 (0.7 %), 6.82 / 9.44 / 10.5, 19.6 us | perf | `python3 tools/bench/run.py reqresp_outstanding_mtu9000` | S3 section 0 |
| BL-2 | the same sweep: `tcp_framed` at 1024 open; `udp_mmsg` at 512 open (its last number) | 156 170 (library 0.92); 191 927 | perf | same | S3 section 0 |
| BL-3 | 64 open: library, `tcp_framed`, `udp_mmsg` | 28 656; 146 353 (ratio 0.20); 189 600 | perf | same | S3 section 0 |
| BL-4 | one open request: library requests/s, p50 ms; `tcp_framed` | 735, 1.18; 62 473, 0.0143 | perf | same | S3 section 0 (F-008) |
| BL-5 | MTU 1500 form (1 KiB blocks): best, at 1024 open; at 4096 open with p99 | 93 032 (0.62 of framed TCP); 66 665, 738 ms | perf | `python3 tools/bench/run.py reqresp_outstanding_mtu1500` | S3 section 0 |
| BL-6 | request/response by size, 64 open, 64 B / 4 KiB / 64 KiB: library; `tcp_framed` at 64 KiB | 31 951 / 28 788 / 12 851; 10 846 (library 1.185) | perf | `python3 tools/bench/run.py reqresp_size` | S3 section 3 |
| BL-7 | primary workload under loss 0, 0.1, 1, 5 %: requests/s; p99 ms | 28 592, 24 828, 10 896, 2 677; 2.88, 3.15, 218, 218 | perf | `python3 tools/bench/run.py reqresp_loss` | S4 section 0 |
| BL-8 | burst of 64 datagrams at 1 % mean: stalled samples, longest stall, p99 | 50.6 %, 304 ms, 403 ms | perf | `python3 tools/bench/run.py reqresp_burst_loss` and `python3 tools/bench/stalls.py runs reqresp_burst_loss` | S4 section 0 |
| BL-9 | open loop, library: calibrated 100 %; knee (corrected p99); goodput at overload | 34 497 requests/s; 90 %, 29.4 ms; 32 364 (0.94) | bal | `python3 tools/bench/run.py reqresp_offered_load`, `python3 tools/bench/overload.py runs reqresp_offered_load` | S5 sections 0, 2 |
| BL-10 | incast, requests/s: library at 1 / 16 / 64 requesters; `tcp_framed` at 2 / 64 | 10 250 / 117 800 / 182 400 (21 %); 114 200 / 150 500 | bal | `python3 tools/bench/run.py reqresp_incast`, `python3 tools/bench/scaling.py runs reqresp_incast` | S6 section 0 |
| BL-11 | recovery from the timer: burst of 1 to 16; outage 5 s; request held 10 s; one-way restart | 201.7 to 202.9 ms; first completion 6207 ms; 12 618 ms (loop quiet 5669 ms); back in 49 to 193 ms | bal | `python3 tools/bench/run.py reqresp_recovery_burst` (likewise `reqresp_outage`, `reqresp_hold_message`, `peer_restart_oneway`), `python3 tools/bench/recovery.py runs <sweep>` | S7 section 0 |
| BL-12 | send thread's sleep 1 ms to 20 us (scratch build): requests/s at 1 / 64 open | 782 to 6 540 / 33 852 to 81 795 | bal | `python3 tools/profile/profile.py run reqresp_open64` (recipe in [bottlenecks.md](bottlenecks.md) B-1) | S8 B-1 |
| BL-13 | one-way, library, 64 B / 1 KiB: messages/s; CPU ns per message (framed TCP) | 425 203 / 341 759 (5.7 %); 4 988 / 6 557 (2 206 / 3 225) | perf | `python3 tools/bench/run.py msgsize_iops --only variant=unoptimized` | S3 section 1 |
| BL-14 | one-way ceilings, 64 B / 1 KiB, million messages/s: `udp_mmsg`; `tcp_framed`; iperf2 TCP | 0.987 / 0.697; 0.617 / 0.468; 0.723 / 0.667 | perf | `python3 tools/bench/ceilings.py runs msgsize_iops --variants tcp_framed,udp_mmsg,udp_raw,iperf_tcp,iperf_udp` | S2 |
| BL-15 | batching of datagrams: `udp_mmsg` (32 per call) over `udp_raw` (1 per call), 64 B to 1 KiB | 1.11, 1.11, 1.13, 1.16, 1.13 | perf | same | S2 |
| BL-16 | one-way loss, library filter: messages/s at 0.001 / 1 / 5 / 25 %; at 50 % and above | 337 848 / 117 481 / 44 098 / 394; no number (F-034) | perf | `python3 tools/bench/run.py loss_wide` | S4 section 1 |
| BL-17 | one-way open loop, library: achieved at 100 % and at overload (of offered) | 238 702; 142 959 (0.404) | bal | `python3 tools/bench/run.py offered_load_iops`, `python3 tools/bench/overload.py runs offered_load_iops` | S5 section 1 (F-037) |
| BL-18 | one-way 1 KiB, library, 4 CPUs: unidirectional; bidirectional (both directions summed); CPU ns per message | 255 252 (8.2 %); 308 035 (4.0 %); 8 977 / 9 467 | bal | `python3 tools/bench/run.py pattern_oneway` | [pattern_oneway](../../../results/pattern_oneway.md) (this stage) |
| BL-19 | one-way N:1, library, 1 / 4 / 32 senders: messages/s, jain index; `tcp_framed` at 4 senders | 247 400 / 299 600 (34 %) / 252 900; 1.00 / 0.96 / 0.58; 1.28 million | bal | `python3 tools/bench/run.py peers_iops`, `python3 tools/bench/scaling.py runs peers_iops` | S6 section 2 (F-041) |
| BL-20 | cores: library one-way at 1 CPU; at 2 or more; request/response at 1 CPU / 4 CPUs | 189 300; 335 000 to 349 000 flat; 37 930 / 28 430 | perf | `python3 tools/bench/run.py cores_iops`, `python3 tools/bench/run.py reqresp_cores`, `python3 tools/bench/scaling.py runs cores_iops` | S6 section 4 |
| BL-21 | bulk 1 MiB, GB/s: iperf2 TCP; `tcp_framed`; `udp_mmsg`; library with 1 / 4 / 8 KiB blocks; 256 MiB (8 KiB blocks) library; `tcp_framed` | 15.31; 1.823; 0.664; 0.752 / 1.795 / 1.810; 1.620; 1.672 | perf | `python3 tools/bench/run.py msgsize_bulk`, `blocksize_bulk`, `msgsize_bulk_8k` | S2, S3 section 2 |
| BL-22 | noise bound per class | `reqresp` 6 %, `iops` 6 %, `bulk` 5 % | perf | env.md section 7 (the command is there); `python3 tests/bench/test_noise.py` holds the file | S1 |
| BL-23 | H4 row: 64 MiB transfer on the responder, 0 % loss: p99 ms (alone); requests kept; at 1 % loss requests/s with and without | 33.6 (2.88); 0.88; 10 934 and 10 896 | perf | `python3 tools/bench/run.py reqresp_mixed_transfer_64mib`, `reqresp_mixed_loss`, `reqresp_loss` | S4 section 2 |
| BL-24 | fairness at overload, 2 to 16 requesters: lowest jain index (library; `tcp_framed`) | 0.9988; 0.9995 | bal | `python3 tools/bench/run.py reqresp_fairness_overload`, `python3 tools/bench/overload.py runs reqresp_fairness_overload --fairness` | S5 section 3 |

## 5. Hypotheses (`ideas/ideas.md` section 6; R-10: each tested separately, a negative result is a result)

| Id | Statement (short) | Verdict | Evidence and command |
| --- | --- | --- | --- |
| H1 | a message-oriented transport beats a byte stream for some workload classes | **not supported at 0 % loss on the classes tested; not tested where it would show (loss, round trip)** | library over framed TCP: one-way 0.69 to 0.77 (BL-13, BL-14), 64 open 0.20 and 0.92 at 1024 open (BL-1 to BL-3), bulk 0.41 to 0.99 (BL-21); ahead only for 64 KiB request/response (1.19, BL-6) and from 32 requesters (1.14, 1.21 with a 21 % spread at 64; BL-10, `tcp_framed` there is limited by its one responder thread). Framed TCP under loss and round trip needs `tc netem`: not run (section 7). Orientation only; would flip if the netns rows show framed TCP's stall under loss (`python3 tools/bench/run.py reqresp_loss_netns` after the cycle) |
| H3 | separating reception from delivery controls retransmission and resources better | **partly: cost measured, benefit not tested** | the received confirmation stops retransmission (every loss row delivers the same set); the separate delivered confirmation is the second confirmation: about 100 confirmation bytes per 4 KiB request (S3), the responder's send thread 96.5 % in the schedule and `delivered_repeats` 1 gives 1.6 times one-way (B-4, F-046: `python3 tools/profile/profile.py run oneway_cores4_delivered1`); removing it is W-4 (Q-014, R-24); no row compares resource control with and without the split |
| H4 | no inter-message head-of-line blocking improves the tail | **supported for the library, in part; not tested against TCP** | with a 64 MiB transfer on the responder the median round trip is unchanged at 0.1, 1 and 5 % loss and the rate equal to the requests alone (BL-23, S4 section 2): a lost message delays only itself (p99 is one 200 ms timeout). Two exceptions found: a started large message goes before later ones (p99 33.6 ms against 2.88 at 0 % loss, W-3: `reqresp_mixed_transfer_64mib`), and one held request stops the whole loop once 65 536 ids are past it (BL-11, F-043, W-1: `reqresp_hold_message`). The stream's side needs netem |
| H5 | a batch-oriented engine lowers CPU per message | **supported for datagram batching; not tested for the library's engine** | `udp_mmsg` (32 per call) against `udp_raw` (1): 11 to 16 % more messages/s and 9 to 17 % less CPU per message (BL-15). The library has no unbatched variant to compare; its CPU per message is 2.0 to 2.3 times framed TCP's (BL-13), its cost in the confirmation container work (B-4) and allocations (B-8: 8 to 21 per message); batching of frames in framed TCP (`--batch`, `--cork`) is not varied by any sweep |
| H8 | tuned kernel networking approaches kernel bypass for some workloads | **not tested; only the kernel side's ceilings are measured** | loopback ceilings: raw UDP 0.99 million messages/s at 64 B, iperf2 TCP 15 GB/s (BL-14, BL-21); the bypass side is out of M0 (R-7) |
| H2 | cumulative ACK-of-ACK frees state at low overhead | not tested (the mechanism's cost is measured, no counterfactual) | confirmation bytes per request about 100 (S3), 0.12 to 0.40 confirmation datagrams per message, the pending-confirmation state about 6 s of traffic (S6 section 3; `python3 tools/bench/scaling.py runs reqresp_incast --state`; O-095) |
| H6, H9, H10 | zero-copy; message-aware scheduling; fewer duplicated reliability mechanisms | not tested | not built; the observation H9 would be judged against is W-3's (BL-23) |
| H7 | shared-nothing scaling near linear | not tested | not built (R-7). Within one context: N:N is 3.6 to 4.6 times 1:1 on a shared CPU set, no thread saturates (S6 section 1); lanes (W-11) not run (section 7) |

## 6. Limitations and defects

Every row is a finding of the register ([../findings/README.md](../findings/README.md)) with a witness (`tools/witnesses/F-NNN/run.sh`; its `expected.txt` is the output); none is re-filed here.
"To" says where the item is parked or which stage the report's list of candidates lists it under (proposals for the owner, never requirements: findings are not requirements).
`tools/check_findings.py --report plans/m0-poc/p4-baseline/report.md` (in the gate) holds that every unresolved finding of the register is a row here and every row has a finding id and, for the unresolved, a witness.
F-013 (the original's packets per second against the current build) is explained, not open ([../findings/README.md](../findings/README.md); [../findings/reference-original-numbers.md](../findings/reference-original-numbers.md)).

| Finding | Class | What (state: orientation only) | Evidence | To |
| --- | --- | --- | --- | --- |
| F-007 | protocol | any datagram creates a peer; no admission; idle eviction exists, a returning evicted peer is not tested | S6 section 3 | roadmap W-13 (M2) |
| F-008 | library | the send thread sleeps 1 ms when idle: round trip floor 1.18 ms, rate = open requests over it | S3, S6, B-1 | P5 candidate B-1 |
| F-009 | protocol | no version or magic field in the header | wire-changes of P1 | M1 wire revision |
| F-015 | peer counter | `tx_delivered_confirmed` counts the end marker too | witness | goes away with W-4 (P5-S3) |
| F-020 | benchmark tool | raw UDP rows through the loss shim fail: the unpaced sender overruns the shim | S4 section 1 | owner, O-090 |
| F-022 | measurement | the library's one-way 1 KiB point varies up to 21 % over nine repeats on this host | S1, noise.json | the noise bound lists it |
| F-023 | library | `stop()` can return false after a clean stop (flaky under TSan, about 1 in 30) | gate | owner, O-098 |
| F-027 | harness and library | 4 MiB messages with 1 KiB blocks: sender memory 14.5 GiB, `bounded_memory` fails; window 4 gives 32 MiB at the same rate | S1, S3, B-6 | P5 candidate B-6; W-14 |
| F-029 | benchmark tool | a run's record fails when the memory series is above the collectors' peak (intermittent) | S1, S6 | owner, O-102 (default: the runner takes the run again) |
| F-030 | baseline measurement | framed TCP at a 512 B read buffer runs in two clusters (cause not established) | S2 | open, no consumer |
| F-031 | baseline measurement | raw UDP loses requests above 512 open; framed TCP fails `bounded_memory` at 4096 open | S3 | harness; do not use as reference there |
| F-033 | library and protocol | a reassembly bound a few messages deep collapses the 4 KiB-block rate to a tenth (bistable, no flow control) | S3, B-5 | P5 candidate B-5; W-7 (M1, M2) |
| F-034 | protocol | the one-way run does not end from 50 % loss (one in five at 25 %) | S4 section 1 | roadmap W-1, W-2 |
| F-035 | test | `stop_sequence` fails about once in 50 runs under ASan/UBSan (a failure of the gate; rerun) | S4 | with F-023 (O-098) |
| F-037 | library and harness | one-way overload: goodput 0.60 of the closed-loop rate, 17 % of data datagrams sent again (cause not separated) | S5, B-7 | P5 candidate B-7; W-7 |
| F-038 | baseline measurement | the baselines record no corrected latency or schedule lag in open loop | S5 | harness (suite, S10 to S14) |
| F-039 | baseline measurement | the baselines take one destination: no 1:N and N:N rows | S6 | harness |
| F-040 | baseline measurement | raw UDP one-way with several senders never ends, and holds the runner for minutes | S6 | harness |
| F-041 | library | one-way from many senders: flat aggregate, unequal shares (jain 0.58 at 32), kernel drops, threads below 0.7 busy | S6, B-4 | P5 candidate B-4; W-7, W-14 |
| F-042 | test peer | the request/response requester never sends again after the responder restarts (15 of 15); one-way resumes | S7 section 4 | harness (parked: not a library result) |
| F-043 | protocol | one request held back longer than the sender's room (65 536 ids) stops the whole loop: W-1 measured | S7 section 2 | roadmap W-1 (M1, M2) |
| F-044 | protocol | recovery waits for the doubling timer: 1.2 s idle after a 5 s outage, 3 s after a burst of 256: W-2 measured | S4, S7, B-2 | roadmap W-2; B-2's key is a P5 lever |
| F-045 | benchmark tool | `tools/udp_shim.py` reads the original wire format in its trace and strip option | S7 | tool, open |
| F-046 | library | the responder's confirmation schedule is ordered-container work (96.5 % of its send thread); `delivered_repeats` 1 gives 1.6 times | S8, B-4 | P5 candidate B-4; W-4 |
| F-061 | library | `on_error` runs under a peer's mutex (`confirmations_overflow`): a callback that asks its context deadlocks (filed after P4, by the code review) | P4a-S3, witness | fixed in P4a-S4 (still in the P4 reference build; [regressions.md](../findings/regressions.md)) |
| F-062 | library | `send()` accepts a message for a peer evicted meanwhile: never sent, no event, state `unknown` (filed after P4, by the code review) | P4a-S3, witness | fixed in P4a-S4 (still in the P4 reference build; [regressions.md](../findings/regressions.md)) |
| F-063 | library | unblocking a non-IPv4 address with `blacklist()` stops the whole instance (filed after P4, by the code review) | P4a-S3, witness | fixed in P4a-S4 (still in the P4 reference build; [regressions.md](../findings/regressions.md)) |
| F-064 | library | a second `start()` after a failed one returns and the context is dead, `failed()` false (filed after P4, by the code review) | P4a-S3, witness | fixed in P4a-S4 (still in the P4 reference build; [regressions.md](../findings/regressions.md)) |
| F-065 | library | `retransmission_retry_limit=4294967295`: the first peer record is never made, under the peer table's mutex (filed after P4, by the code review) | P4a-S3, witness | fixed in P4a-S4 (still in the P4 reference build; [regressions.md](../findings/regressions.md)) |
| F-066 | library | `delivered_repeats=4294967295` means no repeat at all (filed after P4, by the code review) | P4a-S3, witness | fixed in P4a-S4 (still in the P4 reference build; [regressions.md](../findings/regressions.md)) |
| F-067 | library | durations beyond about 292 years wrap: a `delivery_timeout` meant as never expires at once (filed after P4, by the code review) | P4a-S3, witness | fixed in P4a-S4 (still in the P4 reference build; [regressions.md](../findings/regressions.md)) |
| F-068 | test peer | an unwritable `--json`, `--verdicts` or `--summary-csv` is ignored, exit status 0 (filed after P4, by the code review) | P4a-S3, witness | fixed in P4a-S4 (still in the P4 reference build; [regressions.md](../findings/regressions.md)) |
| F-069 | library | a recovery episode can be recorded shorter than the retransmission timeout it began with (filed after P4, by a gate run of the code review) | P4a-S4, witness | open, O-139 |
| F-070 | test | `reliable` can fail in a sanitizer step: it reads the count of eviction callbacks before the callback has run (filed after P4, by a gate run of the code review; rerun) | P4a-S4, witness | open |
| F-071 | library | a message can be given up after fewer retransmissions than `retransmission_retry_limit`, or none, when a round of the sender has room for fewer than are due (filed after P4, by P4a-S5) | P4a-S5, witness | open, O-142 |
| F-072 | library or verdict | a one-way 1 KiB run can fail `bounded_memory` on a late step of the receiver's resident size (filed after P4, by P4a-S6: seen once) | P4a-S6, evidence of the run | open |

Fixed during P4, with a regression test: F-026, F-028, F-032, F-036, F-047, F-048 ([../findings/regressions.md](../findings/regressions.md)); F-047 (the report read the profile tool's folder as a sweep) was found and fixed in this stage; F-048 (a counter of the baselines' responder went down in its series) was found by the gate of S10 and fixed with it.
The register rows F-006, F-007 and F-009 (findings of the audit against the original) carried a stale status ("confirmed"); they now carry the dispositions of the P1 report.
Not a finding but a standing condition: the gate's sanitizer steps can fail on F-023 or F-035; a failure at `stop_sequence` is rerun once and named.

## 7. Not run, and not tested (each with the command that takes it)

Not run (environment not confirmed, O-067): the runner refuses these sweeps with the failing check. After the owner's cycle (`tools/env/README.md`, "The owner's cycle"; review first with `--dry-run`; the commands are also in
[../p3-bench-infra/report.md](../p3-bench-infra/report.md) section 6) each is `python3 tools/bench/run.py <name>` then the report command:

| Sweep | What it would show | Root step before it |
| --- | --- | --- |
| `reqresp_rtt`, `reqresp_loss_netns`, `loss_wide_netns` | round trip 0.1 to 50 ms, loss by RTT, framed TCP and raw UDP under the same netem: **the crossover of MDP and TCP under loss**, H1 and H4 against TCP, where the fixed 200 ms timer is 4 round trips at 50 ms | `sudo tools/env/netns.sh --mtu 1500 up` (the sweep sets its own netem) |
| `reqresp_heterogeneous` | four requesters on different paths (also needs a path per peer in the planner) | the same, one path per peer |
| `mtu_netns`, `reqresp_outstanding_netns` | real MTUs 1500 and 9000 on a veth (the loopback forms of S3 are the block size alone) | `sudo tools/env/netns.sh --mtu 9000 up` |
| `offload_iops`, `reqresp_offload` | offloads on and off | `sudo tools/env/offload.sh --all off up` |
| `sockbuf_iops`, `reqresp_sockbuf` | socket buffers 128 KiB to 16 MiB | `sudo tools/env/sysctl.sh --buffers 33554432 up`; `sudo tools/env/sysctl.sh down` afterwards |
| `reqresp_outstanding_physical` | a physical pair of hosts (O-005) | a second host |

Not run for another reason: raw UDP through the loss shim, `python3 tools/bench/run.py loss_wide_shim --only variant=udp_mmsg,udp_raw` (F-020, O-090); the shim's repeats 3 to 5 (battery): `python3 tools/bench/run.py loss_wide_shim --only variant=unoptimized`;
`udp_mmsg` one-way at 4 or more senders beyond one repeat (F-040): `python3 tools/bench/run.py peers_iops --only variant=udp_mmsg`; the library at 64 senders, 4 more repeats (F-029): `python3 tools/bench/run.py peers_iops --only variant=unoptimized --only value=64`.
Restart rows are ineligible by construction (O-079) and reported as expected-against-observed ([S7](s7-results.md) section 0).

Not tested (no sweep, no tool, or no driver): framed TCP batching, cork and nodelay; `udp_mmsg` at 16 and 64 MiB; a TCP socket buffer above 128 KiB; one-way sizes between 1 KiB and 1 MiB; the message completion time as a distribution; a step-down of the offered load (no driver, O-111);
fairness between unequal sources; N independent pairs each on its own cores (lanes, W-11: the planner shares one CPU set, O-113); 1:N and N:N of the baselines (F-039); eviction under load and a returning evicted peer; a reorder window beyond the 200 ms timer; Gilbert-Elliott burst loss;
lock contention and kernel-side profiles (root: `sudo sysctl -w kernel.perf_event_paranoid=1`, `sudo perf lock record`, `sudo bpftrace`: the commands are in [s8-results.md](s8-results.md), not run). No drive I/O was run.

**Retake on the `performance` profile and governor.** All of the numbers above are orientation only; they become results when, as the owner, on AC: `powerprofilesctl set performance` and `sudo cpupower frequency-set -g performance`
(`tools/env/cpu.sh --dry-run up` prints it; O-060, O-100). The runner never sets either. S5, S6 (but its cores rows), S7, S8 and `pattern_oneway` were taken on `balanced`, S1 to S4 on `performance` with the `powersave` governor: **everything is retaken**, S5 to S9 first
(their ratios to S3 are not carried). The runner skips complete runs, so a retake goes to a new folder and the baseline's `runs/` stays as it is (the report without `--orientation` writes results only for runs with no `power_state` flag):

```
python3 tools/bench/validate/validate.py all                                        # the validation (O-091) on the new state, then derive noise.json again (env.md section 7)
R=runs-performance                                                                  # git-ignored, like runs/
for s in msgsize_iops msgsize_bulk msgsize_bulk_large tcp_buffer_iops cores_iops reqresp_cores                                           # S1, S2
         reqresp_outstanding_mtu1500 reqresp_outstanding_mtu9000 reqresp_write_outstanding reqresp_read_outstanding reqresp_size reqresp_size_boundary blocksize_iops blocksize_bulk msgsize_bulk_8k   # S3
         reqresp_loss reqresp_burst_loss reqresp_mixed_transfer_64mib reqresp_mixed_transfer_256mib reqresp_mixed_loss loss_wide loss_wide_shim   # S4
         reqresp_offered_load offered_load_iops reqresp_fairness_overload                                                                  # S5
         reqresp_incast reqresp_topology topology_iops peers_iops                                                                          # S6
         reqresp_recovery_burst reqresp_outage reqresp_hold_message reqresp_duplication reqresp_reordering reqresp_peer_restart peer_restart_oneway   # S7
         pattern_oneway ; do python3 tools/bench/run.py $s --runs-dir $R ; done
python3 tools/bench/report.py $R --out results-performance                           # no --orientation: results
python3 tools/profile/profile.py run <job> --out $R/profiles/<job> --publish results-performance/profiles   # S8: every job of tools/profile/configs.toml (profile.py list)
```

After the cycle (O-067) the first table of this section is run on top. The suite does all of this from one command (`./run_benchmarks.sh all`; `./run_benchmarks.sh preflight` prints the commands that turn the skipped items on, and `./run_benchmarks.sh run --resume <directory>` takes them afterwards); this report's list is what it covers (`python3 tools/bench/suite_inventory.py --check`).

## 8. Raw-bundle policy

* **Committed**: `results/` (the tables of every sweep, `.runs.csv` with one row per run and its commit, state, kind and metrics, plots with their sources, `env.md`, `noise.json`, `profiles/<job>/` summaries, flame graphs and folded stacks, `baseline-builds.md`): 1062 files, 20 MiB. `python3 tools/bench/report.py runs --out results --orientation --check` re-derives the 346 tables and plots byte for byte
  from the raw runs, and `python3 tools/profile/flamegraph.py --check results/profiles` checks every picture against its source.
* **Not committed**: the raw runs, `runs/<sweep>/<run>/` (`run.json`, `series.csv`, the peers' JSON, CSV and verdict files, logs, the commands, `bench.json`, `plan.json`, `status.json`): 2042 folders, 5.3 GiB, and the profile jobs' raw (`runs/profiles/<job>/raw/`: perf data, `perf stat`, strace): 82 folders, 6.6 GiB, on this host in the repository's git-ignored `runs/`. They are described, not archived by the repository.
  Without them the tables cannot be re-derived, only read; with them, `--check` is the proof that the committed tables are the runs'. The runs set aside (battery, dirty tree, noisy neighbour) were moved to scratch folders and are not kept. To keep the bundle (the owner's step: it writes outside the repository):
  `tar -C runs -cf - . | zstd -T0 -o /path/to/mdp-p4-baseline-runs.tar.zst`, and `sha256sum` it next to the build ids of section 2.
* **Anything a table cannot show** (a column the report does not carry) has a reader that takes it from the raw runs (`extras.py`, `stalls.py`, `overload.py`, `scaling.py`, `recovery.py`, `unfinished.py`, `ceilings.py`, `profile.py rates`), each held by a test in `tests/bench/` or `tests/profile/`.

## 9. P5 candidates, open items, and what waits for the owner

**P5 candidates derive from the S8 list only** ([bottlenecks.md](bottlenecks.md), B-1 to B-9, ranked by the measured gain on the S3 to S7 rows with the primary workload first; "recoverable" there is an estimate with its probe): B-1 the 1 ms sleep (2.4 times at 64 open), B-2 the retransmission timer (2.5 times at 1 % loss),
B-3 bulk with 1 KiB blocks, B-4 the confirmation schedule (1.6 times one-way), B-5 the reassembly bound, B-6 sender memory at large messages, B-7 one-way overload, B-8 allocations, B-9 histograms. B-10 and B-11 are not bottlenecks. Nothing in this report adds a candidate; a finding is a candidate only through that list.
**To roadmap or protocol-goals, not P5**: the protocol limitations of section 6 (W-1, W-2, W-7, W-13, W-14), lanes (W-11), the wire revision (F-009's version field). **Harness items** (the baselines' fan-out and corrected latency, F-042, the step-down driver, a pairs topology in the planner) are the suite's and P5-S1's: listed, not decided.

Ledger rows that still need the owner, and what each blocks (the defaults stand until revised; none blocks the report):

| Row | Question | Blocks |
| --- | --- | --- |
| O-060, O-100, O-097 | the `performance` profile and governor | every number being a result; the retake of section 7 |
| O-067 (O-061, O-089) | the environment cycle | every row of the first table of section 7; H1 and H4 against TCP; the crossover under loss and round trip |
| O-090 | pacing of the raw UDP senders through the shim, or the runner's limit | the raw UDP loss curves (F-020) |
| O-098 (F-023, F-035) | how `stop()` settles | the gate's sanitizer steps being reliable for P5 |
| O-095 | cap or shorten the delivered-entry retention | memory growth at high rates (M1) |
| O-102, O-103 | the record check's bound (F-029); documenting F-027 | nothing now; retakes may lose a run |
| O-107, O-109, O-110, O-111, O-113, O-114, O-115 | the defaults of S2 to S8 (sweeps added, what was not covered, the scratch-build probe, user-space profiles) | review at acceptance; O-113's lanes row and O-111's step-down need a tool change |
| O-079 | the restart rows are ineligible by construction | whether P4 judges them by other rules |
| O-105 | P4a's last commit is the new starting build | P5-S1's re-take of this baseline |
| O-116 | the defaults of this stage | review at acceptance |

## 10. Gate and checks of this stage

`./run_tests.sh` once on the last tool commit (`aa3beb7`, all steps passed on the first take; result also in [STATUS.md](../../STATUS.md), "P4-S9 done"); the generators `--check` (including `tools/baseline_builds.py`); `tools/check_links.py` (every relative link of the plan, docs and results pages: written in this stage, in the gate;
it checks files, not the anchors inside them) and `tools/check_findings.py --report` (section 6), both held by `tools/selftest_plan_checks.py`.
