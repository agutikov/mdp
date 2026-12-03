# P2 report: metrics and correctness

Closes phase P2. Every run below was taken by one command, `tools/report_p2_runs.sh`, on the tree of the closing
commits (release build `build/`; allocation figures from `build/alloc`, mutations from `build/mutation`; no file of
`src/` or `include/` differs from the commit before this stage, `git diff --stat 365af51 -- src include` is empty;
the run records' `git.dirty` is true because the process files of this stage were not yet committed when the script
ran), and the values are pasted from its output. The script prints what the host is first:

```
OUT=$(mktemp -d); tools/report_p2_runs.sh $OUT > $OUT/report.txt        # sections 0..10 of the output
ac online: 1; platform_profile: balanced; governor: powersave; perf_event_paranoid: 2; CLK_TCK: 100
NOT performance: every number below is orientation only, profile=balanced
```

**Every number in this report is orientation only, profile=balanced** (AC on, governor `powersave`, hybrid
i9-14900HX with SMT, kernel 7.3.4, `lo` with `noqueue` and MTU 65536, runs unpinned, release build, C++23). The
owner's rule is that only AC plus `performance` gives a result; the profile was not changed (host rules). None of
these numbers enters a result table; what the phase delivers is the shape of each (which field, which relation
holds). A re-take gives other values within the spread of section 8.1. Each pasted line is a line of
`tools/metrics_table.py $OUT/rN --peer sender|receiver [--page NN]` (the fields each catalogue metric names, read
from the run record of the run, `docs/run-record.md`); `rN` is the run named in the script's output.

## 1. What P2 delivered

| Stage | Result | Where |
| --- | --- | --- |
| S1 catalogue | 77 metrics on 13 pages, each with formula, unit, source, cost, status and the check that fails when its definition is violated; index generated | `docs/metrics/`, `tools/gen_metrics_index.py --check`, `tests/metrics/` |
| S2 timing | library histograms (log-linear, fixed memory, off by default), message trace ring, intended-time latency in the peer | `include/mdp/histogram.h`, `docs/statistics.md`, [s2-overhead.md](s2-overhead.md) |
| S3 recovery | retransmission latency, retry count, recovery time, reorder distance; scripted faults; F-014 fixed | `docs/metrics/06-recovery.md`, `tests/test_recovery.cc` |
| S4 collectors | per-thread CPU, RSS, context switches, socket drops, host UDP/IP counters, softirqs, `ss`, `perf stat`, allocations (test build), stability, environment fingerprint; a missing source is `available: false` with a reason | `tools/collect/` |
| S5 verdicts | seven run verdicts from one evaluator; four mutations, each of which must be caught | `src/peer/verdicts.cc`, `docs/metrics/13-verdicts.md`, `tests/mutation/` |
| S5b MTU guard | a datagram larger than the MTU is an error, never fragmented (R-23) | `docs/api.md`, `tests/test_mtu.cc`, `tools/env/mtu_netns.sh` |
| S5c stop sequence | `stop(network, application)`: closing, network closed, application drains; the closing notice (W-17, R-24, R-25) | `../open_questions/stop-sequence-design.md`, `tests/test_stop.cc` |
| S6 run record | one folder per run, `run.json` and `series.csv`, generated schema and field tables, a validator | `docs/run-record.md`, `tools/validate_run.py`, `tools/run_record.py` |
| S7 this report | `tools/report_p2_runs.sh` re-takes every run here; `tools/metrics_table.py` reads the catalogue's metrics from a record | |

## 2. The headline workload (Q-013): 4 KiB request/response

Run R1 (script section 1): `python3 tools/collect/run_collected.py build/src/peer/mdp_peer --build-dir build --out $OUT/r1 --count 20000 --size 4KiB --outstanding 16 --pattern reqresp --config latency_histograms=true,recovery_histograms=true`
(a requester and a responder on loopback, 16 requests open, `block_size` 1 KiB so a request is four datagrams,
`packet_retransmission_timeout=20ms` as every collected run sets it). The run's last line: `eligible for goodput
claims`. The headline metrics of Q-013:

| Headline metric | Value in R1 | Read from (re-take: `tools/metrics_table.py $OUT/r1 --peer sender`) |
| --- | --- | --- |
| completed requests per second | 9392.3 requests/s (goodput label) | `02 requests_per_s`: `msgs_per_s=9392.3, responses_received=20000, requests_timed_out=0, late_responses=0` |
| round trip p50 / p99 / p99.9 | 1572.86 / 3145.73 / 3145.73 µs (max 3303.34, mean 1653.07) | `04 tail_rtt`: `rtt_us_p50=1572.86, rtt_us_p90=2621.44, rtt_us_p95=2883.58, rtt_us_p99=3145.73, rtt_us_p999=3145.73, rtt_us_max=3303.34, rtt_count=20000` |
| CPU per request, requester | 78.0 µs | `08 cpu_utilization_process`: `cpu_user_s=0.8552, cpu_system_s=0.705531`; (0.8552 + 0.705531) / 20000 requests |
| CPU per request, responder | 69.1 µs | `tools/metrics_table.py $OUT/r1 --peer receiver --page 08`: `cpu_user_s=0.770309, cpu_system_s=0.610786`; (0.770309 + 0.610786) / 20000 |
| retransmitted share | 0 without loss; 0.0190432 at 1 % loss (R3, section 3.3) | `07 retransmitted_share`: `retransmitted_bytes_share=0, tx_decided_retransmission_bytes=0` |
| receiver socket drops | 0 | `10 socket_drops`: `drops=0, rcvbuf_errors=0, sndbuf_errors=0, in_errors=0, in_datagrams=166500, out_datagrams=166501` |
| recovery of a request after a burst | 20.7312 ms (R4: 20 datagrams lost in a row, 20 ms retransmission timeout) | `tools/metrics_table.py $OUT/r4 --peer sender --page 06`: `request_recovery_ms=20.7312, request_recovery_known=True` |

Readings. The round trip is queueing, not the network: with 16 requests open Little's law gives 16 / 9392.3 =
1.70 ms, and the mean measured is 1.65 ms (`rtt_us_mean=1653.07`). The unloaded round trip needs `--outstanding 1`;
the open-loop run R5 (section 3.2) at 4000 requests per second has `rtt_us_mean=1388.78`, above 1 ms, consistent with the
library's sender thread sleeping 1 ms when it has nothing to send (F-008, a P5 candidate). **CPU per request is
computed, not exported**: the catalogue lists `cpu_per_request` as `partly` (no summary field divides the CPU by
requests), and the responder's `cpu_ns_per_msg` is wrong by construction (F-017: it does not count the responses it
sends; `cpu_ns_per_msg=68868.4` at the responder against `38948.5` at the requester for about the same CPU). The
recovery of a request after a burst is the 20 ms retransmission timeout plus a round trip: `request_recovery_ms` is
measured from the last filter drop to the completion of the latest request that took a timeout. All of it is on
loopback (section 8.1).

## 3. One real run per category

The ideas' table (`plans/ideas/ideas_phase0.md`, "Phase 2") has twelve categories. For each: the run, and the
pasted lines of `tools/metrics_table.py` for the catalogue metrics of the category (page number first). A metric that
is `partly` or absent from a run says why. The thirteenth page, run verdicts, is section 4.

### 3.1 Throughput and goodput (pages 01, 02), run R2

`python3 tools/collect/run_collected.py build/src/peer/mdp_peer --build-dir build --out $OUT/r2 --count 50000 --size 1KiB --outstanding 256 --pattern uni --config latency_histograms=true,recovery_histograms=true,message_trace_capacity=64`
(one-way, 1 KiB, 256 open; `tools/metrics_table.py $OUT/r2 --peer receiver --page 01 02`):

```
01 tx_packets_per_s [available]: tx_packets_per_s=7609.68, tx_packets=3482
01 rx_packets_per_s [available]: rx_packets_per_s=109432, rx_packets=50066
01 tx_bytes_per_s [partly]: tx_bytes=2500880
01 rx_bytes_per_s [partly]: rx_bytes=52202416
01 messages_per_s [available]: msgs_per_s=109303, rate_source=rx_verified, window_s=0.457444, rx_verified=50000, tx_confirmed=0
01 payload_bytes_per_s [available]: payload_gbytes_per_s=0.111926, payload_gbit_per_s=0.895411, window_s=0.457444
02 goodput_messages_per_s [available]: msgs_per_s=109303, primary_label=goodput, rate_source=rx_verified, rx_verified=50000, verification_clean=True, drain_completed=True, exit_status=0
02 goodput_payload_bytes_per_s [available]: payload_gbytes_per_s=0.111926, rx_verified_bytes=51200000, tx_payload_bytes=0, primary_label=goodput
from series.csv (instance rows of this peer): samples=16, seconds=0.669, tx_bytes_per_s=3.73824e+06, rx_bytes_per_s=7.80305e+07
```

The sender of the same run (`--peer sender --page 01 02`): `msgs_per_s=108943, rate_source=tx_confirmed,
primary_label=wire rate`: a sender alone counts what the peer confirmed and verified nothing, so its rate is a **wire
rate**; the receiver's, counted from verified messages after a drained, clean run, is **goodput** (Q-003).
`tx_bytes_per_s` and `rx_bytes_per_s` are `partly`: no summary field, the rate is the change of the `tx_bytes` /
`rx_bytes` counters between the first and last sample of `series.csv` (last line above, computed by the tool over the
0.669 s of the series, which includes start-up and drain; the window rate is `payload_gbytes_per_s`).

### 3.2 Latency and tail latency (pages 03, 04), runs R2, R1 and R5

One-way time exists at a receiver (`oneway_*`, one host only, O-006); the confirmation time at the sender; the round
trip in a request/response run; the library's own stamps (`latency_histograms=true`) split the confirmation into
queue wait, network and receive wait. `tools/metrics_table.py $OUT/r2 --peer receiver --page 03 04`, and `--peer sender`:

```
03 oneway_time (R2 receiver): oneway_count=50000, oneway_us_mean=1141.11, oneway_us_p50=1310.72, oneway_us_p90=1703.93, oneway_us_p95=1966.08, oneway_us_p99=2359.3, oneway_us_p999=2709.35, oneway_us_max=2709.35
03 confirmation_time (R2 sender): confirm_count=50000, confirm_us_mean=1975.78, confirm_us_p50=2097.15, confirm_us_p90=2883.58, confirm_us_p95=3145.73, confirm_us_p99=3407.87, confirm_us_p999=3592.93, confirm_us_max=3592.93
03 delivery_confirmation_time (R2 sender): queue_wait={n=50001 p50=589823 p99=1310719 p99.9=1427180 max=1427180 ns}, confirm={n=50001 p50=1966079 p99=3407871 p99.9=3407871 max=3484224 ns}, network={n=50001 p50=1310719 p99=2621439 p99.9=2883583 max=2888405 ns}
03 message_trace (R2 sender): capacity=64, records=50001, overwritten=49937
03 rtt (R1 sender): rtt_count=20000, rtt_us_mean=1653.07, rtt_us_p50=1572.86, rtt_us_p90=2621.44, rtt_us_p95=2883.58, rtt_us_p99=3145.73, rtt_us_p999=3145.73, rtt_us_max=3303.34
```

Latency from the intended send time (coordinated omission): a closed loop has none (`confirm_intended_count=0`); an
**open loop** counts from `start + n / rate`. R5: `... --out $OUT/r5 --count 10000 --size 4KiB --pattern reqresp --config latency_histograms=true,recovery_histograms=true --sender-args "--rate 4000msg/s"`
(`--peer sender --page 03`):

```
03 rtt (headline): rtt_count=10000, rtt_us_mean=1388.78, rtt_us_p50=1441.79, rtt_us_p99=2621.44, rtt_us_p999=2731.11, rtt_us_max=2731.11
03 latency_from_intended_time: rtt_intended_count=10000, rtt_intended_us_mean=1389.18, rtt_intended_us_p50=1441.79, rtt_intended_us_p99=2621.44, ...
03 schedule_lag: late_sends=0, schedule_lag_max_us=493.626
```

The generator stayed on its schedule (`late_sends=0`), so the two agree to a few tenths of a microsecond; a generator
that fell behind would show it in the intended figures only. **Percentile resolution**: histograms are log-linear
with 8 sub-buckets per power of two; a percentile is the upper edge of its bucket, never below the true value and
less than 12.5 % above it (`percentile_estimate`, held by the check `percentile_reference`; `1572.86`, `2621.44`,
`3145.73` are bucket edges, so p99 and p99.9 are often equal). 20000 samples leave 20 above p99.9: a bucket edge of
few samples, not a stable figure.

### 3.3 Reliability and recovery (pages 05, 06), runs R3 and R4

R3: `... --out $OUT/r3 --count 20000 --size 4KiB --outstanding 16 --pattern reqresp --config latency_histograms=true,recovery_histograms=true --sender-args "--drop-rate 0.01 --seed 3" --receiver-args "--drop-rate 0.01 --seed 7"`
(1 % of the datagrams each end sends are dropped by the peer's seeded fault filter; `tools/metrics_table.py $OUT/r3 --peer sender --page 05 06`):

```
05 datagrams_lost [available]: tx_packets=86027, rx_packets=86156, tx_data_packets=80782, rx_data_packets=80742, ... filter_tx_dropped=849, filter_rx_dropped=0
05 datagrams_retransmitted [available]: retransmissions_data=1563, blocks_retransmitted=1563, blocks_sent=80781, retransmissions_confirmation=101271, tx_data_packets=80782, tx_decided_retransmission_packets=1578
05 datagrams_duplicated [available]: duplicates_dropped=738, blocks_duplicate=742, stale_dropped=0, rx_queue_full=0, filter_duplicated=0, rx_data_packets=80742
05 datagrams_reordered [available]: reordered_seen=780, reorder_distance={n=780 p50=95 p99=159 p99.9=377 max=377}
05 datagrams_malformed [available]: rx_malformed_packets=0, ...
05 messages_given_up [available]: messages_timed_out=0, messages_peer_restarted=0, tx_timed_out=0, tx_peer_restarted=0, tx_messages=20000, tx_confirmed=20000, pending_transmissions=0
05 messages_missing [available]: rx_missing=0, rx_sources=1, rx_sources_ended=0
05 messages_duplicated_to_application [available]: rx_duplicates=0, rx_mismatches=0
06 retransmission_latency [available]: retransmission_latency={n=1578 p50=20971519 p99=23068671 p99.9=41003258 max=41003258 ns}, tx_decided_retransmission_packets=1578
06 retry_count [available]: retry_count={n=20001 p50=0 p99=2 p99.9=4 max=4}, block_retry_count={n=80000 p50=0 p99=1 p99.9=1 max=2}
06 recovery_time [available]: recovery_time={n=601 p50=23068671 p99=62914559 p99.9=63205973 max=63205973 ns}, episodes_unrecovered=0
06 request_recovery_time (headline) [available]: request_recovery_ms=0, request_recovery_known=False
06 spurious_retransmissions [available]: duplicates_dropped=738, stale_dropped=0, filter_duplicated=0, tx_decided_retransmission_packets=1578
```

Every request was answered exactly once (`rx_missing=0`, `rx_duplicates=0`, all `messages_given_up` counts 0), at
half the loss-free rate (`msgs_per_s=4896.09`, `02 requests_per_s` of R3, against 9392.3 in R1): retransmission
timeouts, not bandwidth. Retransmission latency is the 20 ms timeout (`p50=20971519 ns`, a bucket edge). The ideas'
"undelivered packets and messages" is `messages_given_up`: a message is delivered or given up, no datagram is
"undelivered". `retransmissions_confirmation=101271` is **not** loss: it counts repeats of the delivered
confirmation (`delivered_repeats`; the second confirmation leaves in P5, Q-014), and it is 95070 in the loss-free R1.
`request_recovery_time` is known only with a scripted fault or an outage: with random drops it reads
`request_recovery_known=False`, never 0.

R4: `... --out $OUT/r4 --count 20000 --size 4KiB --outstanding 16 --pattern reqresp --config latency_histograms=true,recovery_histograms=true --sender-args "--script drop@5000x20"`
(the sender loses 20 consecutive data datagrams from its 5000th, five requests of four blocks; `--peer sender --page 06`):

```
05 datagrams_lost: tx_packets=83151, ... filter_tx_dropped=20
06 retransmission_latency [available]: retransmission_latency={n=20 p50=20847208 p99=20847208 p99.9=20847208 max=20847208 ns}
06 recovery_time [available]: recovery_time={n=2 p50=21400675 p99=21400675 p99.9=21400675 max=21400675 ns}, episodes_unrecovered=0
06 request_recovery_time (headline) [available]: request_recovery_ms=20.7312, request_recovery_known=True, rtt_us_p50=1572.86, rtt_us_max=21811.7
```

20 datagrams dropped, 20 retransmissions, all recovered after one timeout (`recovery_time`: two episodes of
overlapping requests, 21.4 ms); the burst costs the tail (`rtt_us_max=21811.7`) and nothing else (`rtt_us_p99=3145.73`).
The relations hold for every scripted pattern in `tests/test_recovery.cc` (`meson test -C build recovery`): counts
and bounds derived from the timeout and back-off, no clock.

### 3.4 Protocol overhead (page 07), runs R1 and R3

`tools/metrics_table.py $OUT/r1 --peer sender --page 07` (no loss) and `$OUT/r3` (1 % loss):

```
R1 07 header_overhead: tx_data_packets=80001, tx_bytes=84717704
R1 07 confirmation_overhead: tx_confirmation_bytes=1197556, tx_confirmation_packets=3185, tx_bytes=84717704
R1 07 heartbeat_overhead: tx_heartbeat_bytes=72, tx_heartbeat_packets=2, tx_bytes=84717704
R1 07 retransmitted_share (headline): retransmitted_bytes_share=0, tx_decided_bytes=84717704, tx_decided_retransmission_bytes=0
R1 07 protocol_overhead: tx_bytes=84717704, tx_data_bytes=83520076, tx_data_packets=80001, tx_confirmation_bytes=1197556, tx_heartbeat_bytes=72
R3 07 retransmitted_share (headline): retransmitted_bytes_share=0.0190432, tx_decided_bytes=86510064, tx_decided_retransmission_bytes=1647432, filter_tx_dropped=849, filter_duplicated=0
```

The decomposition adds up (`overhead_decomposition`): 84717704 bytes sent = 83520076 of data datagrams + 1197556 of
confirmations + 72 of heartbeats; the data datagrams carry 80001 headers of 20 bytes (one per 1 KiB block, 1600020
bytes), the payload `tx_payload_bytes` 81920000 and the 56 bytes of the end marker (1600020 + 81920000 + 56 = 83520076). The share counts what the sender **decides** to send, before the
packet filter (F-014, O-043), so a retransmission the filter drops still counts: 1647432 of 86510064 is 0.0190432.

### 3.5 Resources (page 08), runs R1 and R6

`tools/metrics_table.py $OUT/r1 --peer sender --page 08`, and the collectors' text report of R1 (the
`run_collected.py` output, threads of the requester):

```
08 cpu_utilization_process [available]: cpu_user_s=0.8552, cpu_system_s=0.705531, run_s=2.33425
08 cpu_utilization_thread [available]: cpu_recv_thread_s=0.41, cpu_send_thread_s=0.46, cpu_app_threads_s=0.37, cpu_threads_known=True, run_s=2.33425
08 rss [available]: rss_bytes=1339392, rss_peak_bytes=8683520
08 reassembly_memory [available]: reassembly_bytes=0, reassembly_bytes_peak=4104
08 queue_peak [partly]: (a summary has the last value; the series gives the highest sampled one, below)
    thread mdp-recv cpu 0.41 s share 0.177 / mdp-send 0.46 s 0.198 / peer-rx 0.30 s 0.129 / peer-gen 0.27 s 0.116 / peer-evt 0.05 s / mdp_peer 0.02 s
from series.csv: pending_transmissions_sampled_max=16, pending_confirmations_sampled_max=6164, incomplete_messages_sampled_max=1, reassembly_bytes_sampled_max=4104, delivery_queue_length_sampled_max=7
```

Allocations need the counting allocator (`build/alloc`, `-Dcount_allocs=true`); the release build prints
`allocations=unavailable (not a -Dcount_allocs=true build run with the counter preloaded)`, never 0. R6
(`python3 tools/collect/run_collected.py build/alloc/src/peer/mdp_peer --alloc-lib build/alloc/tests/libmdp_count_allocs.so --out $OUT/r6 --count 20000 --size 4KiB --outstanding 16 --pattern reqresp`;
`--peer sender|receiver --page 08`): requester `allocations=914973, allocated_bytes=251286737,
allocations_per_message=22.8743`; responder `allocations=893259, allocations_per_message=44.663`. Per request:
914973 / 20000 = 45.7 at the requester and 893259 / 20000 = 44.7 at the responder (the responder's per-message figure
divides by the requests only: the F-017 denominator again). The counter counts the whole process, library and peer
together (O-045), and slows the run: allocation and rate figures are never from the same run.

### 3.6 CPU efficiency (page 09), run R1

`tools/metrics_table.py $OUT/r1 --peer sender --page 09`:

```
09 cpu_ns_per_message [available]: cpu_ns_per_msg=38948.5
09 cpu_ns_per_payload_byte [available]: cpu_ns_per_byte=9.50891, cpu_ns_per_msg=38948.5
09 cpu_per_request (headline) [partly]: cpu_ns_per_msg=38948.5, responses_received=20000
09 messages_per_s_per_core [available]: cpu_ns_per_msg=38948.5, messages_per_cpu_s=25674.9
09 cycles_per_message [available]: cycles_per_message=60447.3, cycles_per_payload_byte=14.7576, instructions_per_message=99839.7, instructions_per_cycle=1.65168, counter_scope=user, owner_command=sudo sysctl -w kernel.perf_event_paranoid=1  (not run by the collectors)
```

Cycles and instructions are the hardware counters of `perf stat -p`, **user space only** (`counter_scope=user`:
`kernel.perf_event_paranoid` is 2, so the kernel's share, most of a datagram's cost on loopback, is not counted;
CPU seconds do include system time). On a host with a higher paranoid level the three counter figures are
`available: false` with the reason and the owner's command. `cpu_per_request` is `partly`: sections 2 and F-017.

### 3.7 Kernel (page 10), run R1

`tools/metrics_table.py $OUT/r1 --peer sender --page 10`:

```
10 socket_drops (headline) [available]: drops=0, rcvbuf_errors=0, sndbuf_errors=0, in_errors=0, no_ports=1, in_csum_errors=0, mem_errors=0, in_datagrams=166500, out_datagrams=166501, socket_receive_buffer=4194304
10 syscall_rate [available]: recvmmsg_calls=6591, sendmmsg_calls=3770, recvmmsg_datagrams=83313, sendmmsg_datagrams=83188
10 batch_size [available]: (the same four counters: 83188 / 3770 = 22.1 datagrams per sendmmsg, 83313 / 6591 = 12.6 per recvmmsg)
10 socket_buffer_size [available]: socket_receive_buffer=4194304, socket_send_buffer=4194304
10 context_switches [available]: voluntary_ctxt_switches=1075, involuntary_ctxt_switches=3, minor_faults=303, major_faults=0
10 ip_fragmentation [available]: frag_oks=0, frag_fails=0, frag_creates=0, reasm_reqds=0, reasm_oks=0, reasm_fails=0, reasm_timeout=0
10 softirq_share [available]: net_rx=166710, net_tx=0, total=180193, net_rx_share=0.925175, net_tx_share=0
10 socket_queues [available]: rx_queue_peak=102656, tx_queue_peak=2304, recv_q_peak=132608, send_q_peak=0, socket_receive_buffer=4194304
```

`in_datagrams` and `out_datagrams` are the counters of the whole network namespace (every process on the host): they
bound what the two peers did, they are not theirs. `socket_receive_buffer=4194304` is what the kernel accepted of the
16 MiB the library asked for (`net.core.rmem_max` is 4 MiB; Q-012: warned at start, reported here). A drop shows as
`rcvbuf_errors` (`UdpRcvbufErrors`) and in the socket's `drops`; zero here. The check `socket_drops_consistent` and the
test `collect_kernel` (a socket-buffer overrun: sent = queued + dropped) hold the definition.

### 3.8 Stability (page 11), runs R1 and a fairness run

`tools/metrics_table.py $OUT/r1 --peer sender --page 11`:

```
11 throughput_variance [available]: tx_packets=83188, rx_packets=83313, messages_delivered=20000, tx_packets_cv=0.36142, rx_packets_cv=0.358956, messages_delivered_cv=0.366802, intervals=47
11 stalls [available]: pending_transmissions=0, stall_intervals=0, longest_stall_ms=0
11 per_peer_fairness [available]: rx_sources=1, rx_verified=20000
```

The coefficient of variation is that of the per-interval counts (50 ms intervals): 0.36 means the intervals vary by a
third of their mean (bursty batches), not that the rate wanders. One source has nothing to be fair about, so fairness
is shown with three senders of different speeds against one receiver (script section 7: `mdp_peer --expect-sources 3`
and three senders `--size 4KiB --duration 3s --outstanding 1|4|16`):

```
messages received per source: [2334, 9278, 34064] sources 3 verified 45676 goodput
jain index 0.5555 (1 is equal, 1/n = 0.3333 is one source takes all)
```

$J = (\sum x_i)^2 / (n \sum x_i^2)$ over the per-source counts. Here it measures the senders' different `--outstanding`,
not the library's sharing; the library's own sharing needs equal senders: the scenario `three_to_one` of
`tests/metrics/run_metrics.py` holds $J = 1$ for equal senders that completed.

### 3.9 Internal state (page 12), run R1

`tools/metrics_table.py $OUT/r1 --peer sender --page 12`:

```
12 pending_transmissions [available]: pending_transmissions=0
12 pending_confirmations [available]: pending_confirmations=3986, messages_received=80000
12 incomplete_messages [available]: incomplete_messages=0
12 reassembly_bytes [available]: reassembly_bytes=0
12 delivery_queue_length [available]: delivery_queue_length=0, rx_queue_full=0
12 ccmid [available]: ccmid=20001
12 pccmid [available]: pccmid=20000, ccmid=20001
```

After the drain nothing is pending, incomplete or queued. `pending_confirmations=3986` is **not** zero by design:
entries stay until the peer's watermark passes them, the delivered entries still being repeated (it never exceeds the data
datagrams received: `drained_gauges_zero`). The watermarks never run ahead of each other: the requester's `ccmid=20001`
(what its peer confirmed of what it sent) against the responder's `pccmid=20001` (`--peer receiver --page 12`), and the
requester's `pccmid=20000` against the responder's `ccmid=20000` (`watermark_order`).

## 4. Verdicts, the mutation catches, the stop sequence, the MTU guard

### 4.1 Verdicts (page 13), run R1

Every `mdp_peer` run ends with seven verdicts (`pass`, `fail`, `unavailable`, `not_applicable`), the exit status derives
from them, and a run is eligible for goodput claims only if none failed. R1 at the requester: `integrity pass,
unique_delivery pass, loss_accounting pass, bounded_memory pass, eventual_completion pass, no_library_failure pass,
clock_sane pass`, record field `verdicts.eligible: true` (`tools/metrics_table.py $OUT/r1 --peer sender --page 13` for the
evidence). `tools/verify_run.py` evaluates a verdict document again with the peer's rules and compares it with the
summaries.

### 4.2 The mutation catches

A test build (`-Dmutations=true`, `build/mutation`, selected by `MDP_MUTATION`) breaks one thing at a time; each must be
caught by the verdict meant for it, and the default build must contain none (`python3 tests/mutation/run_mutations.py build/mutation/src/peer/mdp_peer`,
`tools/check_no_mutations.sh build build/mutation`; script section 10):

```
== skip_dedup (on at the receiver, caught at the receiver)
   failed: ['unique_delivery']   exit statuses: {'sender': 0, 'receiver': 1}   run ineligible
== corrupt_after_crc (on at the sender, caught at the receiver)
   failed: ['integrity', 'unique_delivery']   exit statuses: {'sender': 0, 'receiver': 1}   run ineligible
== leak_buffer (on at the receiver, caught at the receiver)
   failed: ['bounded_memory']   exit statuses: {'sender': 0, 'receiver': 1}   run ineligible
== stall_drain (on at the sender, caught at the sender)
   failed: ['eventual_completion', 'loss_accounting']   exit statuses: {'sender': 1, 'receiver': 0}   run ineligible
run_mutations: 0 failures
check_no_mutations: ok (4 mutations: corrupt_after_crc leak_buffer skip_dedup stall_drain )
```

The same scenario without a mutation passes every verdict (a control inside the script). The metric checks have their own
mutation test: `meson test -C build metrics_selftest` breaks a counter or field of a recorded run the way a defect would,
for each check (`selftest: 46 checks, 109 violations caught, 0 failures`).

### 4.3 The stop sequence

`stop(network, application)` (`docs/api.md`): closing (no new peers or message ids), network closed (everything seen is
confirmed and the peers' watermarks have passed it, or the budget ends), the application drains, the rest is dropped and
counted. A closing peer sends a notice naming the ids it refused, so their senders end them as `refused_by_peer` (known
not delivered) instead of retrying to the timeout. Script section 8: the receiver stops after 1 s while the sender keeps
sending for 3 s:

```
receiver: exit_status 0, messages sent 0, confirmed 0, refused 0, verified at the receiving application 12773
  counters: {'tx_closing_packets': 1, 'tx_closing_bytes': 28}
sender: exit_status 1, messages sent 42598, confirmed 12773, refused 29826, verified at the receiving application 0
  counters: {'rx_closing_packets': 1, 'rx_closing_bytes': 28, 'messages_refused_by_peer': 29826}
receiver verdicts: integrity pass, unique_delivery pass, loss_accounting pass, ...; eligible for goodput claims
sender verdicts:   ... loss_accounting fail ...; INELIGIBLE for goodput claims
  FAILED: 29826 messages refused by a closing peer (known not delivered)
```

The exit criterion: what the sender saw confirmed (12773) is what the receiving application got (12773); every other
message is named refused (29826, one notice of 28 bytes); nothing is lost silently. The sender fails `loss_accounting` on
purpose: a message known not delivered is not a clean run (O-048). The test holds the criterion under seeded drop,
duplicate and reorder at several stop moments, in both directions of a 4 KiB request/response run (`meson test -C build stop_sequence`).

### 4.4 The MTU guard

Script section 9 on this host (interface `wlp8s0`, address 192.168.100.9, MTU 1500; no root, nothing on the wire):

```
+ build/src/peer/mdp_peer --listen 192.168.100.9:0 --block-size 4KiB --log-level warn
[context] the largest datagram is 4144 bytes (block_size 4096, 20 header, 28 IPv4 and UDP) but the MTU of 192.168.100.9:40001 is 1500: IP would fragment it, which is refused; use a smaller block_size or raise the MTU
exit status 2
+ build/src/peer/mdp_peer --dest 192.168.100.1:9000 --block-size 4KiB --count 10 --log-level warn
[peers] peer 192.168.100.1:9000 refused (connect): the largest datagram is 4144 bytes (block_size 4096) but the MTU of the path is 1500
exit status 2
```

The first is the interface's MTU at construction, the second the route's MTU at `connect()`: 20 + 4096 + 28 = 4144 bytes
against 1500. Sockets also forbid fragmentation (`IP_PMTUDISC_DO`): a datagram that still does not fit fails with
`EMSGSIZE` and ends that peer's messages as `datagram_exceeds_mtu`; the test `mtu` injects it (`meson test -C build mtu`:
`1/1 mdp:mtu OK`). **Not shown: a real path at MTU 1500 between two namespaces.** `tools/env/mtu_netns.sh` needs root and
is the owner's (O-061, section 7).

## 5. Every metric of the ideas' table

The catalogue covers every metric of the ideas' table. `tools/metrics_table.py OUT/r1 --peer sender` prints a line for each of
the 77, and `tests/run/test_validate_run.py` (class `MetricsTable`, part of the test `run_schema`) fails when one of them has no
line in the committed example run, or when a missing collector figure is printed as a number.

| Ideas' category: metrics | Catalogue metric (page) | Status in the runs |
| --- | --- | --- |
| Throughput: TX/RX packets/s, messages/s, bytes/s | `tx_packets_per_s`, `rx_packets_per_s`, `messages_per_s`, `payload_bytes_per_s`, `tx_bytes_per_s`, `rx_bytes_per_s` (01) | available; the two byte rates are `partly`: computed from two samples of `series.csv`, no summary field |
| Goodput | `goodput_messages_per_s`, `goodput_payload_bytes_per_s`, `requests_per_s` (02) | available at a receiver after a clean drained run; a sender alone has a wire rate |
| Latency: one-way, confirmation, RTT | `oneway_time`, `confirmation_time`, `delivery_confirmation_time`, `rtt`, `latency_from_intended_time` (03) | available; one-way on one host only (O-006), unavailable across hosts; the time to the delivered confirmation is the time to the one confirmation (R-24) |
| Tail: p50, p95, p99, p99.9, max | `tail_*`, `percentile_estimate` (04) | available, estimate below 12.5 % above the true value |
| Reliability: lost, retransmitted, duplicated, reordered, undelivered | `datagrams_lost` to `datagrams_malformed`, `messages_given_up`, `messages_missing`, `messages_duplicated_to_application` (05) | available; injected loss is exact (`filter_*_dropped`), a network's own loss is the difference of the two ends' counters (`wire_conservation`) |
| Recovery: retransmission latency, retry count, recovery time | `retransmission_latency`, `retry_count`, `recovery_time`, `request_recovery_time`, `spurious_retransmissions` (06) | available with `recovery_histograms=true`; `request_recovery_time` known only with a script or an outage |
| Overhead: headers, confirmations, heartbeats, retransmissions | `header_overhead`, `confirmation_overhead`, `heartbeat_overhead`, `retransmitted_share`, `protocol_overhead` (07) | available |
| Resources: CPU per thread, RSS, allocations, queue sizes | `cpu_utilization_process`, `cpu_utilization_thread`, `rss`, `allocations`, `reassembly_memory`, `queue_peak` (08) | available; allocations only in the counting build (otherwise `unavailable (reason)`); `queue_peak` `partly` |
| CPU efficiency: cycles/message, cycles/byte, instructions/message, messages/s/core | `cpu_ns_per_message`, `cpu_ns_per_payload_byte`, `cpu_per_request`, `messages_per_s_per_core`, `cycles_per_message` (09) | available; counters user space only (paranoid 2); `cpu_per_request` `partly` (F-017) |
| Kernel: socket drops, syscall frequency, context switches, batch sizes | `socket_drops`, `syscall_rate`, `batch_size`, `socket_buffer_size`, `context_switches`, `ip_fragmentation`, `softirq_share`, `socket_queues` (10) | available from the host's counters; NIC-level drops, interrupt coalescing and driver queues do not exist on loopback (unavailable: no NIC) |
| Stability: throughput variance, stalls, per-peer fairness | `throughput_variance`, `stalls`, `per_peer_fairness` (11) | available |
| Internal state: pending transmissions, confirmations, incomplete messages, `ccmid`, `pccmid` | the seven of page 12 | available |

## 6. Each stage's exit criterion

Evidence pointers are in the phase README ([README.md](README.md), "Exit criteria met, with evidence"). The gate
(`./run_tests.sh`) on the closing commit and the heavy suite are recorded in `plans/STATUS.md`.

## 7. What the owner has to run

Nothing is needed to read this report. These are the owner's, never run by the agent (host rules):

```
# 1. the MTU guard on a real path at MTU 1500 (namespaces, root): review the commands, then run; paste the output into the P3 environment stage
tools/env/mtu_netns.sh --dry-run run
sudo tools/env/mtu_netns.sh run
# 2. numbers that are results need AC and the performance profile, then the same commands (section 8)
cat /sys/class/power_supply/ACAD/online /sys/firmware/acpi/platform_profile        # want 1 and performance
# 3. optional: hardware counters that include the kernel (O-046); the collectors print this command, never run it
sudo sysctl -w kernel.perf_event_paranoid=1
```

## 8. Measurement hazards and blind spots

### 8.1 This host and these runs

| Hazard | What it does here | How to see it |
| --- | --- | --- |
| **Power profile** | `balanced` with governor `powersave` (intel_pstate): the clock follows load and policy, so every number here is orientation only; battery and AC differ by a large factor on this laptop (owner's note: check AC and `performance` before measuring) | script section 0; the fingerprint's `label` is in every record |
| **Run-to-run spread** | three more runs of the R1 command gave 9518.9, 9306.3 and 9602.1 requests/s (R1 of the script: 9392.3), RTT p50 1572.86 µs each time, p99 2883.58 to 3145.73 µs, p99.9 3145.73 to 3353.68 µs. One run illustrates; a result needs repeats (P3) | `for i in 1 2 3; do python3 tools/collect/run_collected.py build/src/peer/mdp_peer --build-dir build --out $OUT/rep$i --count 20000 --size 4KiB --outstanding 16 --pattern reqresp --config latency_histograms=true,recovery_histograms=true; done`, then `peers[0].summary.msgs_per_s` of each `$OUT/rep*/run.json` |
| **Loopback is not a network** | no NIC, no wire delay, MTU 65536 (the 1500-byte rules are not exercised, section 4.4), no queue (`noqueue`), offloads on for `lo` in the fingerprint, the sender's work runs in the receiver's softirq (`softirq NET_TX 0`, `NET_RX` share 0.925), both ends share caches; loss is the peer's filter, not a queue overflowing | fingerprint `interfaces.lo`; `tools/metrics_table.py $OUT/r1 --page 10` |
| **SMT and hybrid cores** | 32 logical CPUs: 16 P cores (with SMT siblings) and 16 E cores (`cpu.hybrid_core_types`); runs are unpinned, so a thread may sit on an E core or beside a busy sibling and the same command differs by that. `perf` counts the two core types on separate lines and the collectors add them; **`running_percent` below 100 is the share of the time on the other core type here (R1: 14 % at the requester, 8 % at the responder), not a multiplexing loss**; the description of that field in `docs/run-record.md` says "multiplexed" and is wrong on a hybrid CPU (open, P3) | `perf stat -e cycles:u,instructions:u -- sh -c 'i=0; while [ $i -lt 30000 ]; do i=$((i+1)); done'` prints `cpu_atom/` and `cpu_core/` lines whose percentages add to 100; `--cpu-sender`, `--cpu-receiver`, `--cpu-app` pin threads (`docs/peer.md`) |
| **Per-thread CPU clock resolution** | `/proc/<pid>/task/*/stat` counts in clock ticks, `CLK_TCK=100`: 10 ms, so a thread's CPU is a multiple of 0.01 s (`cpu_recv_thread_s=0.41`), about 0.4 % of a 2.3 s run per tick and thread; the process total from `getrusage` is finer | script section 0 prints `CLK_TCK`; test `collect_threads` |
| **`perf_event_paranoid=2`** | counters are user space only: the kernel's cycles (most of a datagram's cost on loopback) are not in `cycles_per_message`, while CPU seconds include them; the two disagree by construction | `counter_scope=user` in the record; O-046 |
| **Sanitizer memory slack** | the memory verdict's slack (16 MiB plus four of the largest messages) is too small for ASan's quarantine (it grew the resident memory 22 MiB over 6000 messages of 256 bytes: not a leak), so sanitizer runs pass `mdp_peer --rss-slack`; a leak smaller than the slack per run is not seen | O-049; the sanitizer steps of `./run_tests.sh` |
| **Windows of the numbers** | a run limited by `--count` has `window_basis` `count` and ends at the last completion; `series.csv` starts with the peer's writer, so a rate computed from it includes start-up and drain (0.669 s against 0.457 s of the window in R2) | `window_s` in the summary and the `seconds` of the series line |
| **Host counters are the host's** | `in_datagrams`, `out_datagrams`, softirq shares and `ss` queues are of the whole namespace: other traffic on the machine is in them, a collector run has no isolation | `tools/metrics_table.py $OUT/r1 --page 10` |
| **Short fixed timeouts** | collected runs use `packet_retransmission_timeout=20ms`, `peer_heartbeat_delay=10ms`, `retransmission_retry_limit=60`: recovery times are multiples of 20 ms by this choice, not the library's defaults | `CONFIG` in `tools/collect/run_collected.py`; `library_config` in the summary |

### 8.2 What the metrics cannot say

- **Percentiles from few samples**: p99.9 of 20000 requests rests on 20 requests and is a bucket edge (section 3.2). A closed
  loop is also coordinated: its latency is queueing at a fixed concurrency (Little's law, section 2); the open loop with
  intended-time latency is the honest tail.
- **Sender idle sleep**: the sender thread sleeps 1 ms when idle (F-008, P5), so the unloaded round trip has a floor of about a
  millisecond that is the library's, not the network's (`rtt_us_mean=1388.78` at 4000 requests per second).
- **One-way times** need one clock: one host only (O-006); across hosts they are `unavailable`.
- **Goodput** is the receiver's verified, drained, clean count (Q-003); every sender-side rate is a wire rate. A run that fails
  a verdict is ineligible: a stop-sequence run in which a peer refuses messages fails `loss_accounting` by definition (4.3).
- **Loss of a real network** is the difference between what one end sent and the other received and needs both records
  (`wire_conservation`); injected loss is exact.
- **`retransmissions_confirmation`** counts repeats of delivered entries, not lost data: large without any loss until the
  second confirmation is removed (Q-014, P5).
- **CPU per request** is computed from `cpu_user_s + cpu_system_s`; `cpu_ns_per_msg` is wrong at a responder (F-017).
- **Allocations** are of the whole process, library and peer together, test build only (O-045).
- **The kernel's cost is invisible** to the counters at `perf_event_paranoid=2`; there is no per-syscall time.
- **Both ends stopping at once** can leave a message neither confirmed nor named in a notice; the sender waits its network
  budget and `stop` returns false (owner question O-059, not implemented).
- **Sanitizer and debug builds** are not benchmarks: only a release build is run for numbers (Q-011).

## 9. Open items and where they went

| Item | Where |
| --- | --- |
| F-017: the responder's `cpu_ns_per_msg` omits its responses | [findings](../findings/F-017-responder-cpu-per-message.md), witness `tools/witnesses/F-017`; milestone open items |
| F-015: `tx_delivered_confirmed` counts the end marker | open until P5 (Q-014) |
| O-059 both ends stop at once (a final notice, a wire change) | [owner ledger](../../owner-ledger.md), [stop-sequence-design.md](../open_questions/stop-sequence-design.md) |
| `lossy_heavy` lost `delivered_by_peer` events once under parallel load; the heavy suite three times and `lossy_heavy` alone three times all passed | [open_questions/README.md](../open_questions/README.md), row `lossy-heavy-delivered-events` |
| Numbers to re-take under `performance` (O-060); the namespace script (O-061) | ledger; section 7 |
| The runner passes `latency_histograms=true` and `recovery_histograms=true`; entry points `run_collected.py`, `run_record.py`, `validate_run.py`, `verify_run.py`, `metrics_table.py`; `--rss-slack` in sanitizer builds | [milestone README](../README.md), "From P2" |
| `running_percent` description wrong on a hybrid CPU | milestone open items; with the collectors' hybrid handling in P3 |
| Placements after M0 (final notice, a per-request CPU field, path-MTU discovery, NIC counters) | [roadmap](../../roadmap.md), "Open items moved up from P2" |
