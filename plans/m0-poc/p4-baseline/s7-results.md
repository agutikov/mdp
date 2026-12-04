# P4-S7 results: recovery and failure

State: **orientation only, profile=balanced, governor=powersave** (AC on) for every number of this page. The profile and the AC state were read at the start (`balanced`, `ac=1`), sampled every 10 s from a watcher that would have stopped the runner the moment either left that state (it did not have to: every
sample of both sittings, 05:26 to 06:04 and 06:19 to 06:49, was `balanced` with AC on) and are recorded in every run's fingerprint (`balanced`, mains on, governor `powersave` on all 32 logical CPUs, in every run of every table: no row pools two profiles). Nothing was changed on the host. Every number is orientation only; ratios against other pages are not carried.

Tables per sweep: `results/<sweep>.md` and `.csv` (build commit, sweep file, repeats, range, IQR, spread, fingerprint, eligibility, runs left out and why), from `python3 tools/bench/report.py runs --out results --orientation` (`--check` re-derives them byte for byte from the git-ignored `runs/`).
The columns the report does not carry (the loop in time, the timer's expectation, the restart) are **`python3 tools/bench/recovery.py runs <sweep>`** (new in this stage, held by `tests/bench/test_recovery_tools.py`): it reads the requester's own series (one sample about every 100 ms, from the start of the process), so it sees an outage or a burst that falls inside the warm-up, which `stalls.py` (window: after the warm-up) does not.
Sweeps at their own spec (no `--quick`): 5 repeats, warm-up 2 s, 4 CPUs (2, 4, 6, 8) shared by every process of a run, loopback (MTU 65536; the 4 KiB rows are the 9000 form, 4 KiB blocks, labelled loopback-only), release build `tools/bench_build.sh`, 10 s runs (burst, duplication, reordering), 20 s (outage), 30 s (hold, restart). Noise bound of the class: `results/noise.json` (`reqresp` 6 %).
**No row is "eligible"** (the label is the governor's, as in S3); every verdict of every counted run holds, **except the restart rows, which fail verdicts by construction (O-079) and are ineligible: they are listed as such below** and read by `recovery.py` with the failed verdicts named.
Build: the library, `mdp_peer` and the baselines are the tree of `d904b4f` (`git diff d904b4f HEAD -- src include` is empty); the runs carry the commit they were taken at, `31f4656352b6` (burst, outage, duplication, reordering, request/response restart) and `8996c066b62e` (hold, one-way restart, and the 3 retakes below): tools and plans differ, the library does not.
Loss, duplication, reordering, bursts and outages are the **library's own packet filter** (`loss_via=library`: each peer drops, duplicates or delays what it sends; the outage is `--outage T` of the requester: everything it sends, heartbeats and confirmations included, is dropped for T from its first data datagram), the held request is `tools/udp_shim.py`, the restart is the runner's driver (SIGKILL of the responder, started again on its port): none of it is `tc netem`.

## What was taken

| sweep | method | runs taken | in the report | left out, and why |
| --- | --- | --- | --- | --- |
| `reqresp_recovery_burst` (N = 1, 4, 16, 64, 256 consecutive data datagrams of the requester dropped once, 64 open) | filter script `drop@100000xN` | 25 + 2 | 25 | 2 `dirty_tree` (a tracked file was edited while the runner started them), taken again |
| `reqresp_outage` (0, 0.5, 2, 5 s) | filter `--outage` | 20 + 1 | 20 | 1 `noisy_neighbour` (`outage=0.5`), taken again |
| `reqresp_duplication` (0, 0.1, 1, 5, 10 %) | filter `--dup-rate` | 25 | 25 | none |
| `reqresp_reordering` (0, 1, 5, 10, 25 %) | filter `--reorder-rate` (a datagram held back 1 us to 5 ms) | 25 | 25 | none |
| `reqresp_hold_message` (new: 0, 1, 5, 10 s; 16 open) | `tools/udp_shim.py --hold-after 3 --hold-for T` | 20 | 20 | none |
| `reqresp_peer_restart` (0.5, 2, 10 s down) | runner driver `restart` | 15 | 0 | **15 ineligible by construction** (`verdict_failed`: `unique_delivery`, `loss_accounting`, `eventual_completion`) |
| `peer_restart_oneway` (new: the same, one-way 1 KiB, 64 open) | runner driver `restart` | 15 | 0 | **15 ineligible by construction** (`loss_accounting`, `eventual_completion`, `unique_delivery`) |
| `reqresp_heterogeneous` | per-peer netem | 0 | - | not run (environment not confirmed): the runner refused all 40: "needs one network path per peer, and tools/env builds one pair of namespaces: needs owner environment (O-067)" |

Commands (the runner skips complete runs; a run set aside is taken again by naming it):

```
python3 tools/bench/run.py reqresp_recovery_burst ; python3 tools/bench/run.py reqresp_outage ; python3 tools/bench/run.py reqresp_duplication ; python3 tools/bench/run.py reqresp_reordering
python3 tools/bench/run.py reqresp_hold_message ; python3 tools/bench/run.py reqresp_peer_restart ; python3 tools/bench/run.py peer_restart_oneway
python3 tools/bench/report.py runs --out results --orientation
python3 tools/bench/recovery.py runs reqresp_recovery_burst reqresp_outage reqresp_hold_message reqresp_duplication reqresp_reordering reqresp_peer_restart peer_restart_oneway
```

Two changes of tooling were made (O-114): the burst of `burst_drop` starts at the 100000th data datagram of the requester (it was the 5000th: 0.15 s into the run, inside the warm-up, outside the measured window), and the held request is a shim feature (`--hold-after`, `--hold-for`; sweep parameter `hold`; the peer option the brief names was never built, O-074, and P4 changes no code of `src/`).
The expectations below are computed from the retransmission timer, and the tool prints them next to the observation (the formulas are in the first lines of `recovery.py`): with the timeout $t$ = 200 ms (`packet_retransmission_timeout`) and a wait that doubles, the k-th resend of a message is at $t(2^k - 1)$ after its first transmission: 200, 600, 1400, 3000, 6200, 12600 ms.

## 0. Recovery table: expected against observed

4 KiB request/response, the library, closed loop; baseline is the median rate of the series after the warm-up (about 33 thousand requests/s, 11 thousand through the shim at 16 open). "Library recovery" is `request_recovery_ms` of the requester: from the last datagram the filter dropped to the completion of the latest request that waited a timeout or more; "round trip max" is the worst round trip of the run (the held or the last stuck request).

| fault | expected (from the timer) | observed (median [range of 5 runs]) | agrees |
| --- | --- | --- | --- |
| burst of 1, 4 or 16 datagrams (of 64 open) | the hit requests complete after one timeout: 200 ms from the drop; the others flow | library recovery 201.7 [201.6-203.3], 201.8, 202.9 ms; round trip max 202.3, 202.6, 203.1 ms; no stall | yes (+1 to 3 ms) |
| burst of 64 (all open requests) | one round: 200 ms; the loop is quiet for 200 ms | library recovery 202.6 ms; round trip max 204.1 ms; below half the rate for 202 ms (one or two samples: 101 ms with no response) | yes |
| burst of 256 (four rounds of the 64) | the last drop is the third resend (1400 ms), completion at 3000 ms: library recovery 1600 ms, loop quiet 3000 ms | library recovery 1603 [1603-1604] ms; round trip max 3005 ms; quiet 2837 [2835-2937] ms, below half the rate 3038 ms; rate over the window 0.63 of the others | yes |
| outage 0.5 s | first resend through at 600 ms | first completion at 606 [604-607] ms (series: 607); loop idle 0.1 s after the path was back | yes |
| outage 2 s | 3000 ms | 3008 [3007-3009] ms (series 3034); idle 1.0 s after | yes |
| outage 5 s | 6200 ms | 6207 [6206-6208] ms (series 6270); idle 1.2 s after; rate over the window 0.81 of the clean run | yes |
| one request held 1 s (16 open) | completes at the resend at 1400 ms; the others flow (15 of 16 slots: 94 %) | 1408 ms; the others at 90 [85-92] % of their rate before the hold | yes (4 points under the slots' share) |
| held 5 s | completes at 6200 ms; no stall (the sender's room lasts 6.1 s at the baseline rate, 7 s at the rate the others run at) | 6217 [6206-6224] ms; others at 86.5 [84-88] %; no stall (the tool's 111 ms of quiet uses the baseline rate; at the rate the others run at the room lasts 7 s) | yes |
| held 10 s | completes at 12600 ms; the loop quiet from the moment 65 536 ids have been started after the held one: 6.2 s with the baseline rate, **5.7 s with the measured rate during the hold** (86 % of the reference's 11.0 thousand/s) | 12618 [12616-12621] ms; quiet 5669 [5567-5772] ms (below half the rate 5770 ms), ending at 15.7 s; rate over the window 0.77 of the reference (F-043) | yes |
| duplication 0.1 to 10 % | delivered set unchanged; rate within the noise bound (6 %); every duplicate dropped as a duplicate or stale | rate 1.01, 1.02, 1.03, 1.035 times the clean one (spreads 2 to 3.5 %); 95.4 to 96 % of the duplicated datagrams dropped as `duplicates_dropped` or `stale_dropped`; application-visible duplicates 0, mismatches 0, retransmissions 0 | yes |
| reordering 1 to 25 % (each datagram held back 1 us to 5 ms with the probability) | a request waits for its delayed datagram: with 64 open and a mean delay of 2.5 ms, rate = $64 / (64 / R_0 + 2 p \cdot 2.5\,\mathrm{ms})$ | rate 0.999, 0.898, 0.813, 0.624 times the clean one; the model gives 0.975, 0.886, 0.795, 0.609 (within 2.4 %); no retransmission, no duplicate | yes |
| responder killed and started again, **one-way** (0.5, 2, 10 s down) | the new run is recognised at once (Q-008), the messages in the window end as `peer_restarted`, the sender resumes within a heartbeat (100 ms) | recognised 20 ms after the start; 64 messages ended in every run; **back at a tenth of the rate 118 [97-193], 161 [144-168] and 75 [49-79] ms after the responder was started again**, whatever the down time | yes |
| responder killed and started again, **request/response** | the same | the loop never moves again (15 of 15 runs, to the end of the generation and 30 s of drain); 64 requests ended by the restart, 64 responses of the new run counted as duplicates | **no: F-042** |
| heterogeneous paths (four requesters on different netem profiles) | - | not run (environment not confirmed) | - |

## 1. Burst loss and outage (`reqresp_recovery_burst`, `reqresp_outage`)

Table of `python3 tools/bench/recovery.py runs reqresp_recovery_burst reqresp_outage` (state of every row: profile=balanced, governor=powersave; every verdict held; all rows ineligible by the governor's label). Times in ms; ranges over the 5 repeats in brackets; "below half" is the time the samples under half the baseline add up to, "stall" the longest run of samples with no response (resolution 100 ms), "stall ends" the series time (from the start of the process) of the first sample with a response after it.
The `lowest %` of the one-to-16 bursts is the noise of one 100 ms sample (the clean point's is 83 %), not a dip: 63 of 64 requests keep flowing.

| burst_drop | variant | state | runs | baseline /s | lowest % | below half ms | stall ms | stall ends (ms) | recovery ms | round trip max ms | expected | requests sent / received / timed out / unknown | failed verdicts |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| 1 | unoptimized | profile=balanced, governor=powersave | 5 | 3.379e+04 [3.318e+04-3.413e+04] | 79.9 [77.4-81.8] | 0 | 0 | - | 201.7 [201.6-203.3] | 202.26 [201.9-203.59] | recovery 200, stall 0 | 341632 / 341632 / 0 / 0 | none |
| 4 | unoptimized | profile=balanced, governor=powersave | 5 | 3.41e+04 [3.385e+04-3.437e+04] | 79 [77-80.8] | 0 | 0 | - | 201.8 [201.5-203.4] | 202.61 [201.94-203.47] | recovery 200, stall 0 | 340957 / 340957 / 0 / 0 | none |
| 16 | unoptimized | profile=balanced, governor=powersave | 5 | 3.409e+04 [3.335e+04-3.49e+04] | 72.1 [65.2-81] | 0 | 0 | - | 202.9 [201.1-203.6] | 203.11 [201.94-204.09] | recovery 200, stall 0 | 342113 / 342113 / 0 / 0 | none |
| 64 | unoptimized | profile=balanced, governor=powersave | 5 | 3.447e+04 [3.382e+04-3.518e+04] | 0 | 202 [202-203] | 101 [101-102] | 3135 [2931-3240] | 202.6 [201.6-203.6] | 204.09 [202.75-204.43] | recovery 200, stall 200 | 338372 / 338372 / 0 / 0 | none |
| 256 | unoptimized | profile=balanced, governor=powersave | 5 | 3.143e+04 [3.021e+04-3.176e+04] | 0 | 3038 [2937-3039] | 2837 [2835-2937] | 5772 [5768-5969] | 1603 [1603-1604] | 3005.2 [3004.6-3006.9] | recovery 1600, stall 3000 | 242958 / 242958 / 0 / 0 | none |

| outage | variant | state | runs | baseline /s | lowest % | below half ms | stall ms | stall ends (ms) | recovery ms | round trip max ms | expected | requests sent / received / timed out / unknown | failed verdicts |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| 0 | unoptimized | profile=balanced, governor=powersave | 5 | 3.286e+04 [3.26e+04-3.33e+04] | 82.8 [81.9-83.2] | 0 | 0 | - | - | 4.9421 [3.9567-7.1639] | no outage | 658915 / 658915 / 0 / 0 | none |
| 0.5 | unoptimized | profile=balanced, governor=powersave | 5 | 3.515e+04 [3.453e+04-3.536e+04] | 0 | 607 [606-607] | 505 [505-506] | 607 [606-607] | 201.4 [199.3-203.6] | 605.98 [603.65-606.97] | first resend through at 600 | 678743 / 678743 / 0 / 0 | none |
| 2 | unoptimized | profile=balanced, governor=powersave | 5 | 3.424e+04 [3.395e+04-3.476e+04] | 0 | 3034 [3032-3036] | 2933 [2931-2935] | 3034 [3032-3036] | 1092 [1090-1093] | 3008.3 [3006.7-3009.4] | first resend through at 3000 | 587230 / 587230 / 0 / 0 | none |
| 5 | unoptimized | profile=balanced, governor=powersave | 5 | 3.326e+04 [3.255e+04-3.512e+04] | 0 | 6169 [6167-6171] | 6169 [6167-6171] | 6270 [6268-6272] | 1268 [1263-1269] | 6206.7 [6205.7-6208.1] | first resend through at 6200 | 478540 / 478540 / 0 / 0 | none |

Explained in [bottlenecks.md](bottlenecks.md) B-10 (S8). The peer's own `request_recovery_ms` ("recovery ms" column) is 201 [199-204] ms for the 0.5 s outage, 1092 ms for 2 s and 1268 ms for 5 s, against 106, 1008 and 1207 ms from the end of the outage to the first completion in the requester's round trip; it is measured from the last dropped datagram, which is about 100 ms before the outage ends at 0.5 s, to the latest slow completion. The reading of this page is the round trip maximum and the series, not that counter.

Read as: **the recovery time is the retransmission timer's and nothing else**: a loss event costs one timeout (200 ms) per round of retransmissions it hits, the range over 5 runs is 1 to 3 ms of 200, 0.5 ms of 3005. An outage of T is paid as the next step of the doubling wait: 0.5 s costs 0.6 s, 2 s costs 3.0 s, 5 s costs 6.2 s, and the loop is idle for the 0.1, 1.0 and 1.2 s after the path was back (W-2; F-044).
A burst that does not take all open requests costs the hit requests 200 ms and the others nothing (the 64 open give 63, 60 or 48 slots flowing); a burst that takes them all stops the loop for one timeout (64) or three seconds (256: four rounds of 64 requests, 3000 ms; W-1: nothing else is started, the loop is closed). The goodput over the 8 s window of the burst row falls to 0.63 of the others at 256 and is within noise up to 64 (0.99).
The outage row rates (results table): 0.5 s: no loss in the window (it falls in the warm-up; the +6 % over the clean point is the run-to-run difference of 6 % the noise bound allows), 2 s: 0.99, 5 s: 0.81 (the stall of 4.2 s of the window's 18). The round trip p99.9 of these tables is the timer's too: `results/reqresp_outage.md`.

## 2. One request held back (`reqresp_hold_message`; protocol-goals W-1)

4 KiB request/response, 16 open (64 open overloads the Python shim at 33 thousand requests/s: a trial at 64 open showed the responder retransmitting hundreds of thousands of responses, not tabled), through `tools/udp_shim.py`, which drops every transmission of the first request that begins 3 s after its first datagram (1 s after the warm-up) for the time T (0 s: the shim is on the path and holds nothing, the reference).
Command: `python3 tools/bench/run.py reqresp_hold_message` and `python3 tools/bench/recovery.py runs reqresp_hold_message`.

| hold | variant | state | runs | baseline /s | lowest % | below half ms | stall ms | stall ends (ms) | recovery ms | round trip max ms | others during the hold, % of before | expected | requests sent / received / timed out / unknown | failed verdicts |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| 0 | unoptimized | profile=balanced, governor=powersave | 5 | 1.116e+04 [1.104e+04-1.127e+04] | 69.1 [60.7-76.2] | 0 | 0 | - | - | 4.2502 [3.7879-6.7213] | - | no hold | 330237 / 330237 / 0 / 0 | none |
| 1 | unoptimized | profile=balanced, governor=powersave | 5 | 1.106e+04 [1.101e+04-1.109e+04] | 73.5 [67.4-76.6] | 0 | 0 | - | - | 1408.2 [1407.6-1409.6] | 90.2 [85.3-91.5] | held request completes at 1400, loop quiet 0 | 329370 / 329370 / 0 / 0 | none |
| 5 | unoptimized | profile=balanced, governor=powersave | 5 | 1.076e+04 [1.071e+04-1.08e+04] | 68.4 [61.3-71.4] | 0 | 0 | - | - | 6216.8 [6206.4-6223.8] | 86.5 [84.4-87.8] | held request completes at 6200, loop quiet 111.3 | 318280 / 318280 / 0 / 0 | none |
| 10 | unoptimized | profile=balanced, governor=powersave | 5 | 1.03e+04 [1.008e+04-1.047e+04] | 0 | 5770 [5669-5773] | 5669 [5567-5772] | 1.571e+04 [1.571e+04-1.572e+04] | - | 12618 [12616-12621] | 86 [83.8-87.2] | held request completes at 1.26e+04, loop quiet 6235 | 258004 / 258004 / 0 / 0 | none |

Read as: **while one message is held back the rest keeps flowing, at 86 to 90 % of its rate** (15 of 16 slots, so 94 % if the held request cost only its slot; the 4 to 8 points more are not examined), **until 65 536 ids have been started after the held one, and then all of it stops until the held message completes**: at 10 s the loop is quiet for 5.7 s, the held request's round trip is 12.6 s (the resend at 12.6 s is the first one after the 10 s), and the rate over the 28 s window is 0.77 of the reference.
At 1 s and 5 s the resend comes first and there is no stall. The sender's rule is the one of protocol-goals W-1 (the span from the oldest unconfirmed message, `max_enqueued_packets`); at 11 thousand requests/s the room is used up in 6 to 7 s, at the 0.33 million messages/s of a one-way flood in about one timeout. **The delivered set is the reference's**: every run of every value has sent equal to received (and no failed verdict): the held request is answered, once. F-043.

## 3. Duplication and reordering (`reqresp_duplication`, `reqresp_reordering`)

`python3 tools/bench/recovery.py runs reqresp_duplication reqresp_reordering`; round trips in the same table (ms), the rest in `results/`.

| duplication | variant | state | runs | requests/s (spread) | against the first value | datagrams duplicated / delayed by the filter (both peers, run) | dropped as duplicate or stale (both peers) | duplicates or mismatches seen by the application | data retransmissions | round trip p50 / p99 / p99.9 / max ms | failed verdicts |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| 0 | unoptimized | profile=balanced, governor=powersave | 5 | 3.303e+04 (2.4%) | 1.000 | 0 / 0 | 0 | 0 / 0 | 0 | 1.704 / 2.884 / 3.146 / 3.92 | none |
| 0.1 | unoptimized | profile=balanced, governor=powersave | 5 | 3.346e+04 (2.2%) | 1.013 | 725 / 725 | 692 | 0 / 0 | 0 | 1.573 / 2.884 / 3.146 / 4.266 | none |
| 1 | unoptimized | profile=balanced, governor=powersave | 5 | 3.368e+04 (2%) | 1.020 | 6942 / 6942 | 6662 | 0 / 0 | 0 | 1.573 / 2.884 / 3.146 / 4.126 | none |
| 5 | unoptimized | profile=balanced, governor=powersave | 5 | 3.4e+04 (3.5%) | 1.029 | 36146 / 36146 | 34577 | 0 / 0 | 0 | 1.573 / 2.884 / 3.146 / 3.769 | none |
| 10 | unoptimized | profile=balanced, governor=powersave | 5 | 3.417e+04 (2.6%) | 1.035 | 71633 / 71633 | 68336 | 0 / 0 | 0 | 1.573 / 2.884 / 3.408 / 4.526 | none |

| reorder | variant | state | runs | requests/s (spread) | against the first value | datagrams duplicated / delayed by the filter (both peers, run) | dropped as duplicate or stale (both peers) | duplicates or mismatches seen by the application | data retransmissions | round trip p50 / p99 / p99.9 / max ms | failed verdicts |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| 0 | unoptimized | profile=balanced, governor=powersave | 5 | 3.293e+04 (2.9%) | 1.000 | 0 / 0 | 0 | 0 / 0 | 0 | 1.704 / 2.884 / 3.408 / 4.762 | none |
| 1 | unoptimized | profile=balanced, governor=powersave | 5 | 3.29e+04 (4.3%) | 0.999 | 0 / 6936 | 0 | 0 / 0 | 0 | 1.573 / 5.243 / 7.864 / 12.44 | none |
| 5 | unoptimized | profile=balanced, governor=powersave | 5 | 2.958e+04 (3.4%) | 0.898 | 0 / 31550 | 0 | 0 / 0 | 0 | 1.573 / 7.34 / 9.437 / 13.49 | none |
| 10 | unoptimized | profile=balanced, governor=powersave | 5 | 2.678e+04 (2.6%) | 0.813 | 0 / 56868 | 0 | 0 / 0 | 0 | 1.704 / 7.864 / 11.53 / 13.99 | none |
| 25 | unoptimized | profile=balanced, governor=powersave | 5 | 2.054e+04 (0.46%) | 0.624 | 0 / 1.1035e+05 | 0 | 0 / 0 | 0 | 2.359 / 10.49 / 12.58 / 14.65 | none |

Read as: **duplication costs nothing the table can see**: the rate is within the noise bound at every value (1.01 to 1.035 times the clean one, spreads 2 to 3.5 %), the round trip percentiles do not move, and the datagrams per request rise by the duplicated share (2.095 to 2.305 per request, `python3 tools/bench/extras.py runs reqresp_duplication`); the receiver drops 95.4 to 96 % of the duplicated datagrams as `duplicates_dropped` (a block already received) or `stale_dropped` (a message already completed), the rest are copies of confirmations; no duplicate reaches the application and no request is sent again.
**Reordering costs the delay itself and nothing more**: no datagram is dropped as a duplicate, no data is retransmitted (the delay of at most 5 ms is far below the 200 ms timer), and the rate falls as the model says (a request with a delayed datagram waits for it: 0.90 at 5 %, 0.81 at 10 %, 0.62 at 25 %); the round trip p99 rises from 2.9 to 5.2 ms at 1 % and 10.5 ms at 25 %. With the 200 ms timer no reordering window below it is seen by the sender as a loss, so the protocol is not hurt by any reordering the filter makes; a reorder window beyond 200 ms (netem with a long delay) is not tested.

## 4. Peer kill and restart (`reqresp_peer_restart`, `peer_restart_oneway`; O-079)

The runner kills the responder (SIGKILL) 11.4 s into the run (a third of the way through the measured window after the warm-up), starts it again on the same port after 0.5, 2 or 10 s and, when only restarted processes are left, stops it by SIGTERM 2 s after the others ended. **Such a run fails some verdicts by construction (`unique_delivery`, `loss_accounting`: the restarted responder counts only what it received, the requester's in-flight messages end with `tx_peer_restarted`) and is ineligible; the rows say so, and the comparison is the expected against the observed of section 0, not a goodput.**
`python3 tools/bench/recovery.py runs reqresp_peer_restart peer_restart_oneway` ("back at a tenth of the baseline" is the first sample after the start at or above a tenth of the run's baseline rate; the loop of a one-way run is its confirmations received, of a request/response run its responses):

| peer_restart | variant | state | runs | responder killed / started again (s, median) | back at a tenth of the baseline after (ms, median [range]) | runs not back within the run | observed after the start (ms, median) | requests sent / answered / ended by the restart (median) | peers restarted (requester / responder) | stale incarnation datagrams (median) | exit status (requester / responder) | failed verdicts (runs) |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| 0.5 | unoptimized | profile=balanced, governor=powersave | 5 | 11.37 / 12.15 | 118 [97-193] | 0 | 17850 | 1311233 / 1311169 / 64 | 1 / 0 | 1 | 1 / 1 | req/loss_accounting (5), resp/eventual_completion (5), resp/unique_delivery (5) |
| 2 | unoptimized | profile=balanced, governor=powersave | 5 | 11.37 / 13.4 | 161 [144-168] | 0 | 16600 | 1254013 / 1253949 / 64 | 1 / 0 | 1 | 1 / 1 | req/loss_accounting (5), resp/eventual_completion (5), resp/unique_delivery (5) |
| 10 | unoptimized | profile=balanced, governor=powersave | 5 | 11.36 / 21.39 | 75 [49-79] | 0 | 8610 | 895740 / 895676 / 64 | 1 / 0 | 1 | 1 / 1 | req/loss_accounting (5), resp/eventual_completion (5), resp/unique_delivery (5) |

| peer_restart | variant | state | runs | responder killed / started again (s, median) | back at a tenth of the baseline after (ms, median [range]) | runs not back within the run | observed after the start (ms, median) | requests sent / answered / ended by the restart (median) | peers restarted (requester / responder) | stale incarnation datagrams (median) | exit status (requester / responder) | failed verdicts (runs) |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| 0.5 | unoptimized | profile=balanced, governor=powersave | 5 | 11.36 / 12.15 | not within the run | 5 | 17850 | 375725 / 375597 / 64 | 1 / 0 | 1 | 1 / 1 | req/eventual_completion (5), req/loss_accounting (5), req/unique_delivery (5), resp/eventual_completion (5), resp/unique_delivery (5) |
| 2 | unoptimized | profile=balanced, governor=powersave | 5 | 11.35 / 13.4 | not within the run | 5 | 16600 | 376833 / 376705 / 64 | 1 / 0 | 1 | 1 / 1 | req/eventual_completion (5), req/loss_accounting (5), req/unique_delivery (5), resp/eventual_completion (5), resp/unique_delivery (5) |
| 10 | unoptimized | profile=balanced, governor=powersave | 5 | 11.35 / 21.4 | not within the run | 5 | 8600 | 375993 / 375865 / 64 | 1 / 0 | 1 | 1 / 1 | req/eventual_completion (5), req/loss_accounting (5), req/unique_delivery (5), resp/eventual_completion (5), resp/unique_delivery (5) |

Read as: **the library resumes at once**: the one-way sender sees the new run about 20 ms after the responder starts (the log of the requester: "started a new run (incarnation ... -> ...): 64 message(s) to it ended without an answer, what was received from its old run is forgotten"), is back at a tenth of its rate after 49 to 193 ms and at its rate within the next samples, **whatever the down time (0.5, 2 or 10 s)**, with one run ended
(a `peers_restarted` of 1 at the requester, 0 at the new responder, which has no history) and **64 messages of unknown outcome** in every run: the window of the closed loop, which is what the application has to decide about (the library says `peer_restarted`: "outcome unknown"; the test peer counts them as timed out). One datagram of the old run reached the new responder as `stale_incarnation` (1 in every run).
**State released:** the requester's table keeps the one peer (`peer_count` 1, `peers_evicted` 0 in every run, even at 10 s down: the peer held messages it owed, and the new run replaced the old one at its first contact), the messages and what was received from the old run are dropped at that moment (the warning above); the eviction on silence is S6's probe, and what a peer that returns after its record was evicted meets is not tested.
**The request/response form does not resume: F-042**: after the restart the requester sends nothing and completes nothing to the end of the run, 15 of 15, at every down time; the 64 responses of the new run arrive as duplicates of the old run's sequence numbers and do not close their requests. The test peer's closed loop is the limit, not the library (the one-way form of the same restart is back in 0.2 s); the time to resume of the request/response form is therefore "not within the run".
A restart, a kill of a peer that holds nothing, and the return of an evicted peer (F-007: any datagram creates a peer) are the lifecycle rows that remain open for the owner's list.

## 5. What the data says (orientation only, profile=balanced)

* **Recovery time** is a function of the fixed 200 ms timer, not of the network: one timeout per round of retransmissions a loss event hits (bursts of 1 to 64 datagrams of 64 open: 200 ms; 256: 3.0 s), the next step of the doubling wait after an outage (0.5 s: 0.6 s; 2 s: 3.0 s; 5 s: 6.2 s, with 1.2 s of idle after the path is back). Repeats agree to 1 %. There is no adaptive timeout (W-2) and nothing tells the sender the path is back: F-044.
* **Goodput dip:** none up to a burst of 16 (63 slots flow); a loop stall of 200 ms at 64; 0.63 of the others over the 8 s window at 256; 0.81 over 18 s for an outage of 5 s; 0.77 over 28 s for a request held 10 s.
* **Does the rest keep flowing while one message is held (W-1)?** Yes, at 86 to 90 % of its rate, for as long as the sender's room lasts (65 536 ids: 6 to 7 s at 10 thousand requests/s), then no: everything waits for the held message (F-043). The delivered set is the same.
* **Duplication and reordering:** not a problem for the protocol at the filter's levels (duplication to 10 %: unchanged; reordering to 25 % within 5 ms: the delay's cost, 0.62 of the rate at 25 %); the receiver absorbs every duplicate.
* **Kill and restart:** the library recognises a restarted peer in 20 ms and resumes in 0.05 to 0.2 s with 64 messages of unknown outcome; its state of the old run is released at that moment; the request/response test peer does not resume (F-042).
* **Not tested:** heterogeneous paths (four requesters on different netem profiles); an outage or loss as `tc netem` does it (a delay-bearing path: the library's filter drops what a peer sends and holds the delay of reordering to 5 ms); a reorder window beyond the 200 ms timer; peer kill under load other than the 64 open of the closed loop; eviction under load and the return of an evicted peer; recovery on the `performance` profile.

## 6. Found, filed

* **F-042**: the request/response requester never sends another request after the responder is killed and started again (`tools/witnesses/F-042`).
* **F-043**: one request held back for longer than the sender's room stops the whole loop: W-1 measured (`tools/witnesses/F-043`).
* **F-044**: recovery waits for the doubling timer: idle after the path is back, 3 s for a burst of 256: W-2 measured (`tools/witnesses/F-044`).
* **F-045**: `tools/udp_shim.py` reads the original wire format in its trace and strip option (`tools/witnesses/F-045`).
* Seen again: W-1, W-2 (as measurements, with F-043 and F-044), O-079 (the restart rows).

## 7. Not run

| row | why | command |
| --- | --- | --- |
| `reqresp_heterogeneous` (four requesters, RTT / loss / slow-peer mixes, library and `tcp_framed`) | environment not confirmed (O-067); the runner also needs a path per peer, and `tools/env` builds one pair of namespaces | `python3 tools/bench/run.py reqresp_heterogeneous` after the owner's cycle and a planner that builds one path per peer |
| outage as `tc netem` 100 % loss for T (netns) | no netns sweep of the outage exists; the driver is written and not run (needs root) | after the owner's cycle: a copy of `reqresp_outage.toml` with `[environment] kind = "netns"` and a pinned `mtu`; `python3 tools/bench/run.py <copy>` |
| burst loss, duplication and reordering as netem | environment not confirmed | the same, with `loss_via` unset and `rtt` set for reordering (`reorder` needs a delay in netem) |
| a request held back by an option of `mdp_peer` | not built (O-074): the shim does it | none: `reqresp_hold_message` |
| the restart rows as results (eligible) | ineligible by construction (O-079) | whether P4 judges restart rows by other rules is the owner's |
| the held request at 64 open | overloads the Python shim at 33 thousand requests/s (trial, not tabled) | a paced requester through the shim, or netem: after the owner's cycle |
| every row on the `performance` profile | the host is on `balanced` | the commands above, and the report without `--orientation`, after the owner's switch |

## For the next stages

* S8: profile candidates from this stage: none new. The held request's stop at 65 536 ids and the doubling timer are protocol limits (W-1, W-2), not CPU; the restart of the request/response peer is a harness limit (F-042).
* S9: F-042 to F-045 are the limitation list of this stage; the restart rows are reported as ineligible with the expected-vs-observed of section 0.
* The recovery numbers are to be retaken on `performance` with the same commands.
