# Status

Single place for state. Rules files carry none of it.

| Milestone | Phase | State |
| --- | --- | --- |
| M0 PoC | P1 refactor + instrumentation | **closed** (report: [p1-refactor/report.md](m0-poc/p1-refactor/report.md)) |
| M0 PoC | P1a refinements (libraries, peer bind, F-012/F-013, size model, checksum, buffer design) | **closed** (report: [p1a-refinements/report.md](m0-poc/p1a-refinements/report.md)) |
| M0 PoC | P2 metrics and correctness | in progress: S1, S2, S3 done |
| M0 PoC | P3 benchmark infrastructure | planned, not started |
| M0 PoC | P4 unoptimized baseline | planned, not started |
| M0 PoC | P5 minimal optimizations | planned, not started |
| M0 PoC | P6 results | planned, not started |
| M1–M6 | see [roadmap.md](roadmap.md) | outline only |

Waiting for the owner: [owner-ledger.md](owner-ledger.md) (defaults are
standing until revised).

P1-S0 done (gate `./run_tests.sh`, tag `mdp-original`, `tools/build_original.sh`).
P1-S1 done (findings F-001..F-010 have dispositions with witnesses in `tools/witnesses/`; `TODO.md` absorbed).
P1-S2 done (`src/mdp/mdp.cc` split into units; `tools/invariance/run.py` compares the original and refactored peers; `-Werror` covers `src/`).
P1-S3 done (`mdp::context` owns all state, no mutable globals: `tools/check_no_globals.sh`; errors reported to the owner; invariance holds with a second idle instance).

P1-S4 done (counters/gauges per instance and peer: `stats_snapshot()`; log levels and sinks; JSON/CSV with `docs/stats-schema.json` generated and checked in the gate; F-011 filed).
P1-S5 done (messaging API in `include/mdp/` and `docs/api.md`; synthetic traffic moved to `src/peer/`, gate steps `check_no_traffic_generation.sh`, `check_public_headers.sh`; `examples/` echo pair).
P1-S5b done (logging through spdlog: hand-made logger removed, per-instance named `spdlog::logger`, `config::log{level, logger}`; trace compiled out via `SPDLOG_ACTIVE_LEVEL`; gate step `tools/check_no_custom_logger.sh`).
P1-S6 done (reliable delivery: retransmission with back-off, received/delivered confirmations, monotone watermark, duplicate suppression, bounded delivery queue, idle-peer eviction, drain on stop(timeout), seeded packet filter, loss/duplication/reordering matrix; F-001/F-005/F-011 moved to regressions.md).
P1-S6b done (raw bytes in mdp::buffer and spans, no std::vector of bytes: public `received_message::payload` is `mdp::buffer`; gate step `tools/check_no_byte_vectors.sh`; buffer unit tests extended).
P1-S7 done (messages up to `max_message_size` as blocks: block-window confirmations, selective per-block retransmission, per-round budget with control first, reassembly limited by `max_incomplete_messages`/`max_reassembly_bytes`/`reassembly_timeout` and validated before allocation; size x loss x packet-size grid, flood and invariance tests; F-004 implemented).
P1-S8 done (`mdp_peer` rewritten on the public API: `--dest` with weights, size mixes, `--profile iops|bulk`, open-loop deadline schedule and closed loop, uni/bi/reqresp, payload verification with drain and exit status, JSON/CSV summary with generated schema, CPU pinning via new `receiver_cpu`/`sender_cpu` keys, seeded bit-flip corruption in `loss_filter`; scenario table, size classes and failure demonstrations in `tests/peer/`).
P1-S9 done (P1 closed: report with real runs in `m0-poc/p1-refactor/report.md`; reference numbers of the original re-taken without netem; F-014 filed; cross-instance counter test and invariance harness now exact; `docs/README.md` index; open items moved to `m0-poc/open_questions/` and the owner ledger O-025..O-031).

P1a-A0 done (CLI11 for `mdp_peer`, Glaze for the statistics and summary JSON, project built as C++23; Boost audit and library survey in `m0-poc/open_questions/libraries.md`; README dependency table).

P1a-A1 done (`mdp_peer` binds 0.0.0.0 and takes the first free port from `--port-base`, `--dest PORT`).

P1a-A3 done (F-012 confirmed by witness `tools/witnesses/F-012`: restarted sender on the same address is dropped as stale, and may be told its messages were confirmed; limitation stays per O-024; stale-drop warning added; options in `m0-poc/open_questions/session-restart.md`).

P1a-A4 done (size model of [Q-007](decisions/Q-007-size-model.md): `block_size` 1/4/8 KiB, packet = 20 + block, last block not padded, one whole-message bitmap entry per incomplete message, `max_message_size` derived (7.9 / 127.5 / 511 MiB), `max_packet_size` and `min_packet_size` removed; wire changes in `m0-poc/p1-refactor/wire-changes.md`; `mdp_peer --block-size`; size grid in `tests/test_size_model.cc`).

P1a-A3b done (F-012 fixed: incarnation of a run in every confirmation, [Q-008](decisions/Q-008-incarnation.md); restart recognised before eviction, pending messages end as `peer_restarted`, data waits for the peer's answer, `reset_peer`, `on_peer_restarted`; size model amended to `block - 24` = 7.8 / 127.2 / 510.5 MiB in Q-007; F-012 in regressions.md, corpus `tests/test_restart.cc`).

P1a-A5 done (checksum analysis with measurements in `m0-poc/open_questions/checksum.md`, microbenchmark `tools/bench_checksum/`; O-022 default applied as [Q-009](decisions/Q-009-checksum.md), pending owner review: CRC-32C with the processor's instruction, header field, off by default, header-without-field plus payload; the previous bytewise CRC-32 ran at 0.47 GB/s per core, the instruction at 10.9 GB/s at 8 KiB on a powersave-governor host).

P1a-A6 done (design note `m0-poc/open_questions/buffer-layout.md`: two iovecs per datagram with byte-offset tables, application-header variants a, b, c, c-pad, c2, d compared on a 4 KiB command, receiving into a block pool with block lists, impact on the API; probes `tools/probe_buffer_layout/`: O_DIRECT accepts 4-byte-aligned memory on the NVMe here but sub-page iovecs cost one device request each, GRO scatters coalesced trains into header/payload iovec pairs, GSO/GRO 8.7 times the datagram rate on loopback, MSG_ZEROCOPY copies on loopback; recommendation a proposal, ruling pending O-023).

P1a-A2 done (`tools/compare_original/` run and profile scripts, output `tools/compare_original/result.txt`, benchmark build type `BUILDTYPE` in `tools/bench_build.sh` and `tools/build_original.sh`; release gap 2.8×, debug 22.7×; factor table, per-thread profiles and the remaining gap in `m0-poc/open_questions/throughput-gap.md`; full list with proposals in `m0-poc/open_questions/performance-issues.md`; parity fix: `receive()` moves the payload; F-013 explained; the reference note's 7 % loss corrected as a measurement artifact; owner questions O-032..O-034).

P1a closed (owner's rulings: O-023 agreed, [Q-010](decisions/Q-010-buffer-layout.md); O-032 delivered repeats stay, cheaper structures in P5; O-033 built, [Q-012](decisions/Q-012-socket-buffer-sizes.md): socket buffer sizes read back, warned when capped, `socket` statistics section; O-034 built, [Q-011](decisions/Q-011-release-by-default.md): release is the default build type. Open at milestone level: O-022 review, O-035, F-014 proposed for P2).

Protocol goals (after P1a): the owner's goals kept in `ideas/goals.md` (R-18), analysed against the code and every proposed change planned as W-1..W-16 in [protocol-goals.md](protocol-goals.md) (R-20, placements in `roadmap.md`); primary workload 4 KiB request/response, [Q-013](decisions/Q-013-primary-workload.md) (R-19), written into the P2, P3, P4 and P6 briefs; the root README states the goals and where the code stands. Owner's rulings R-21 ("delivered" = the sender may release the buffer), R-22 (make machinery cheaper for throughput), R-23 (O-037: W-3 into P5, W-9 into M0 as an error: new stage [P2-S5b](m0-poc/p2-metrics/s5b-mtu-guard.md)); O-036 ruled (R-24): the second confirmation is removed, `received_by_peer` is "delivered", [Q-014](decisions/Q-014-delivered-is-received.md), built in P5 (W-4); the owner's stop sequence (`ideas/stop-sequence.md`) planned as W-17, stage [P2-S5c](m0-poc/p2-metrics/s5c-stop-sequence.md), open points ruled (O-038, R-25: defaults agreed).

P2-S1 done (metric catalogue `docs/metrics/`: one page per category of the ideas' table, each metric with formula, unit, source, cost, status and the check that holds it; index generated by `tools/gen_metrics_index.py` (in `tools/generators.list`; `--check` also validates names against `stats.h`, `summary.h` and the config keys, check ids, links); checks in `tests/metrics/`: `metrics_runs` (loopback `mdp_peer` scenarios), `metrics_selftest` (a broken counter or field per check, fixtures are recorded runs), `metrics_histogram` (percentile estimate against an exact reference); breaking `tx_data_packets` in a scratch worktree fails four checks; metrics not exported yet are `not available` with predicate checks, to become run checks in S2..S4; F-014 definition settled in `docs/metrics/07-protocol-overhead.md` (fix in S3, O-039), F-015 filed; headline set of Q-013 marked in the index).

P2-S2 done (timing in the library: stamps the library already took feed `latency_histograms` (per peer and instance: queue_wait, confirm, network, receive_wait; log-linear, `mdp/histogram.h`, percentile less than 12.5 % above the true value) and the `message_trace_capacity` ring, both off by default; `mdp_peer` reports p95 and the latency from the intended send time of an open loop; stats schema 9, peer summary schema 2; catalogue Status updated, predicates turned into run checks `intended_latency_not_below` and `library_latency_consistent`; tests `timing`, `timing_alloc`, `metrics_*`; overhead note in [m0-poc/p2-metrics/s2-overhead.md](m0-poc/p2-metrics/s2-overhead.md), orientation only under the `balanced` profile; O-040; F-016 filed and fixed: `test_restart` read the speed of the sanitizer build (20 ms retransmission timeout, the sender gave up messages), now a long timeout and progress-based waits).

P2-S3 done (recovery and reliability metrics: F-014 fixed (the library counts `tx_decided_*` before the packet filter, the peer's share reads them; witness `tools/witnesses/F-014` now in `tests/peer` as `retransmitted_share_with_filter`, row moved to `findings/regressions.md`, O-039 stands); `recovery_histograms` (off by default) gives per peer and instance `retransmission_latency`, `retry_count`, `block_retry_count`, `recovery_time`, `episodes_unrecovered` and `reorder_distance`, five fixed histograms, nothing tracked off (`timing_alloc` checks both); scripted faults in `loss_filter` and `mdp_peer --script/--outage`; `test_recovery` asserts counts and bounds derived from the timeout and back-off for single drop, burst, periodic, outage, duplicates, reorder window, spurious and blocks, with no machine-speed assertion; catalogue Status updated, predicates turned into seven run checks, three scripted scenarios; stats schema 10, peer summary schema bumped; O-041..O-044).

Next: P2-S4 (planned; nothing starts without the owner's word).
