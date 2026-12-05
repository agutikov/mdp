# M0 — Preliminary proof of concept

Source of intent: [../ideas/ideas_phase0.md](../ideas/ideas_phase0.md) (kept
verbatim). Rulings: [../rulings.md](../rulings.md). Decisions
[Q-001](../decisions/Q-001-preserve-design.md) …
[Q-004](../decisions/Q-004-original-kept-as-tag.md). Primary workload from P2 on:
4 KiB request/response ([Q-013](../decisions/Q-013-primary-workload.md)); the
protocol goals and the gaps each phase measures: [../protocol-goals.md](../protocol-goals.md).

## Goal

Evaluate performance, reliability, scalability and packet-loss resilience of
the existing MDP implementation; compare with TCP and UDP baselines; find its
performance potential through minimal, isolated optimizations.
**Measurement first, optimization second.**

## Scope

In: refactor to a library with an instance API; finish the missing reliability
(data retransmission, duplicate detection, delivery to the application,
fragmentation); instrument; build a reproducible benchmark suite; measure
original, unoptimized and minimally optimized variants; report.

Out (R-7; R-26 brings in splitting a context's threads and workers per role,
[O-104](../owner-ledger.md)): io_uring/AF_XDP/DPDK/RDMA, Seastar and coroutines, multithreading
redesign beyond that, full zero-copy, new congestion control, protocol redesign,
production readiness, Ceph integration.

## Phases

| Phase | Folder | One line | Depends on |
| --- | --- | --- | --- |
| P1 | [p1-refactor](p1-refactor/README.md) | Split, instance API, missing reliability, fragmentation, `mdp_peer` CLI, logs and stats | — |
| P1a | [p1a-refinements](p1a-refinements/README.md) | Libraries (CLI11, Glaze), peer auto-bind, throughput gap to the original, size model, checksum, buffer design note | P1 |
| P2 | [p2-metrics](p2-metrics/README.md) | Metric definitions, collection, integrity and correctness verification | P1 |
| P3 | [p3-bench-infra](p3-bench-infra/README.md) | Baseline peers, environment scripts, runner, collectors, reports | P2 |
| P4 | [p4-baseline](p4-baseline/README.md) | Unoptimized baseline measurements, TCP/UDP comparison | P3 |
| P4a | [p4a-code-review](p4a-code-review/README.md) | Code review and refactor to the C++ Core Guidelines before any optimization; diagrams of the current architecture (R-26). **Closed** | P4 |
| P5 | [p5-optimizations](p5-optimizations/README.md) | Isolated optimizations, one at a time, re-measured; thread decomposition design and implementation (R-26) | P4a |
| P6 | [p6-results](p6-results/README.md) | Report, curves, headroom, roadmap for the next milestone | P5 |

P2 metric definitions may be drafted while P1 runs, but nothing starts without
the owner's word.

## Exit criteria (milestone)

1. `./run_tests.sh` passes, including integrity and loss tests, sanitizer builds.
2. Three variants exist as reproducible builds: **original** (tag
   `mdp-original`), **unoptimized** (end of P1), **optimized** (end of P5).
3. The benchmark suite re-takes every published number from one command each;
   results, inputs and reports are committed, raw runs are not.
4. Every number called goodput satisfies [Q-003](../decisions/Q-003-goodput-needs-verified-delivery.md).
5. TCP vs MDP report with curves: throughput and latency versus message size,
   MTU, loss, RTT, peers, cores; bottlenecks identified with profiles.
6. Findings register has no open wrong-answer row without a witness and an
   owner-visible disposition.
7. Open items moved to [../roadmap.md](../roadmap.md) (M1 and later).

## Open items (moved up from closed phases)

From P1 (closed, report [p1-refactor/report.md](p1-refactor/report.md)):

- Findings F-012, F-013 (owner reports) and F-014 (found in P1-S9): phase
  [P1a](p1a-refinements/README.md) (A3, A2, and the peer fix).
- Limitations filed as work items in [open_questions/](open_questions/README.md):
  `reassembly-release`, `no-flow-control`, `sender-memory-bytes`,
  `reserved-config-keys`, `delivered-best-effort`, `session-restart`,
  `one-way-same-host`, `sender-idle-wait` (F-008, a P5 candidate).
- Reference numbers of the original were re-taken without netem
  ([findings/reference-original-numbers.md](findings/reference-original-numbers.md));
  both builds are `buildtype=debug`, which P1a-A2 examines.
- Owner-ledger defaults taken during P1: O-025 .. O-031.

From P2 (closed, report [p2-metrics/report.md](p2-metrics/report.md); its section 9 lists the blind spots):

- Findings: [F-017](findings/F-017-responder-cpu-per-message.md) (the responder's `cpu_ns_per_msg` did not count its
  responses; fixed at the start of P3 with a run check) and
  [F-015](findings/F-015-delivered-count.md) (open until the delivered confirmation is removed in P5, Q-014).
- Entry points P3's runner calls: `tools/collect/run_collected.py` (a pair on loopback with the collectors; `--config`,
  `--sender-args`, `--receiver-args`), `tools/run_record.py` (`build`, `write`: the run record), `tools/validate_run.py DIR`,
  `tools/verify_run.py` (verdicts), `tools/metrics_table.py DIR` (the metrics of the catalogue read from a record).
  The runner must pass `latency_histograms=true` and `recovery_histograms=true` (and `message_trace_capacity` when it
  wants the trace): all three are off by default, also in `mdp_peer`, so a run without them has no library latency or
  recovery distributions (the peer's own `rtt_*`, `confirm_*` and `oneway_*` need no key).
- Sanitizer builds need a wider memory slack for the `bounded_memory` verdict: `mdp_peer --rss-slack` (O-049; ASan's
  quarantine is not a leak). A run for a result is a release build.
- Numbers to re-take under AC and the `performance` profile before any is a result (O-060): the report, the overhead
  note [p2-metrics/s2-overhead.md](p2-metrics/s2-overhead.md), the example `tools/collect/example/`, and the numbers of P1a
  (checksum, throughput gap), all labelled orientation only where they stand.
- Owner-run: the namespace script `tools/env/mtu_netns.sh` (veth pair at MTU 1500; commands in the report, section 7;
  O-061); optionally `sudo sysctl -w kernel.perf_event_paranoid=1` so that the hardware counters include the kernel
  (O-046; the collectors print it, never run it).
- Metrics that are `partly` in the catalogue: `tx_bytes_per_s`, `rx_bytes_per_s`, `queue_peak` (computed from the CSV
  series by `tools/metrics_table.py`, no summary field), `cpu_per_request` (no field divides the CPU by requests).
- Owner question O-059 (both ends stopping at once) and the defaults taken in P2, O-039 .. O-061.
- Observation, not a finding: row `lossy-heavy-delivered-events` of [open_questions/README.md](open_questions/README.md).

From P3 (closed, report [p3-bench-infra/report.md](p3-bench-infra/report.md); section 5 lists what the harness cannot do yet):

- Owner-run, pending: the environment cycle of [tools/env/README.md](../../tools/env/README.md) (O-067), `sudo tools/env/mtu_netns.sh run`
  (O-061), `sudo python3 tools/bench/validate/netem_readback.py` (O-089), the `performance` profile (O-060); the commands and what is
  re-taken after are in the report, section 6. Physical hosts: O-005.
- Re-take under AC and `performance` before any number is a result: the harness validation (`validate.py all`, O-091), the P2 report and
  the P1a numbers (O-060), the example sweeps of the report.
- Findings: [F-020](findings/F-020-shim-overrun-raw-udp.md) (raw UDP through the shim, O-090), [F-022](findings/F-022-oneway-library-noise.md)
  (the noisy point, O-093), [F-023](findings/F-023-stop-sequence-tsan-flaky.md) (`stop()` returns false after a clean network part: the
  sanitizer steps of the gate can fail on `stop_sequence`, O-098).
- Owner questions that wait: O-079 (restart rows ineligible by construction), O-090, O-093, O-095 (retention of delivered entries, M1), O-098.
- For P4: the noise floor per point (P4-S1, O-085), the `optimized` variant after the tag (O-071), a delay flag for `mdp_peer` and the
  hold-back option (O-069, O-074), the sweeps that are `needs owner hardware` (report, section 2).
- Defaults taken in P3: O-062 .. O-098.

From P4 (closed and accepted by the owner, R-34, [p4-baseline/README.md](p4-baseline/README.md) "Close (S14)"; the manual report is [p4-baseline/report.md](p4-baseline/report.md), its section 9 lists the ledger rows):

- Carried to P5-S1: the **full suite run** (`./run_benchmarks.sh all --reference 5ad1091fd181949ea313d01b187d5c60195a03c4`, procedure [p4-baseline/suite-proof.md](p4-baseline/suite-proof.md) section 6, short form in the guide [tools/bench/README.md](../../tools/bench/README.md), "The benchmark suite"; O-120), its comparison with `results/` and keeping it in `results/suite/<directory>/`; its time (the sequential bound is printed by `./run_benchmarks.sh plan`) against the owner's budget is O-127.
- Owner-run, pending (unchanged from P3): the environment cycle (O-067, O-061, O-089), the `performance` profile and governor (O-060, O-100): until then every number is orientation only and 11 suite items are `not run (environment not confirmed)` (the list and each command: `./run_benchmarks.sh plan`, [report.md](p4-baseline/report.md) section 7).
- Ranked bottlenecks B-1 to B-9 ([p4-baseline/bottlenecks.md](p4-baseline/bottlenecks.md)) are P5's input (P5-S2); the protocol limitations of the report's section 6 (W-1, W-2, W-7, W-13, W-14), lanes (W-11) and the wire version field (F-009) are the roadmap's, not P5's.
- Findings of P4 that are not fixed (design limits, limitations of the harness, performance findings): the register [findings/README.md](findings/README.md) and the report's section 6 (its limitation table is held equal to the register's unresolved rows by `python3 tools/check_findings.py`); a retake of the suite on the final builds is P6-S1.
- The baseline build is the commit of the report's section 2 (local tag `mdp-unoptimized`, R-37); P4a's last commit is the starting build of P5-S1 (O-105).
- Harness items listed, not decided: the baselines' fan-out and corrected latency (F-038, F-039), the step-down driver, a pairs topology in the planner, a delay flag for `mdp_peer`.
- Defaults taken in P4: O-099 .. O-121.

From P4a (closed, [p4a-code-review/README.md](p4a-code-review/README.md); state and sweeps in [../STATUS.md](../STATUS.md)):

- The starting build of P5-S1 (O-105) is named in [p5-optimizations/s1-setup.md](p5-optimizations/s1-setup.md). It was compared with the P4 reference in orientation-only takes ([../../results/p4a/compare.md](../../results/p4a/compare.md)); what they leave open, and the commands for a result state, are O-146.
- Findings that are not fixed: [F-069](findings/F-069-recovery-shorter-than-timeout.md) (O-139) and [F-070](findings/F-070-eviction-callback-after-peer-count.md), with which the TSan step of the gate can fail (`metrics_runs`, check `recovery_time_bounds`; the test `reliable`), as it can on the older [F-023](findings/F-023-stop-sequence-tsan-flaky.md) and [F-035](findings/F-035-stop-sequence-flaky.md) (`stop_sequence`): such a run is run again and named. [F-071](findings/F-071-retransmission-counted-before-sent.md) (O-142) changes what a loss scenario can show: a message can be given up having been sent fewer times than the retry limit says. [F-072](findings/F-072-one-way-memory-step.md): a one-way 1 KiB run failed `bounded_memory` once.
- **Unverified** (an observation of S4: no witness, not filed): `stop()` and `receive()` called with a timeout near `std::chrono::milliseconds::max()` are not covered by the fix of F-067, which holds configured durations.
- Parked by the review: CR-109 to CR-118 (behaviour, O-134), the declaration changes of public headers (O-132, O-133), and what [p4a-code-review/review.md](p4a-code-review/review.md) lists under "Open questions".
- What the checks of the phase do not reach: the gate runs the invariance of the size keys with all of them smallest and all largest only (`tools/invariance/run.py --sizes all` is by name); no invariance or oracle run sends a closing notice.
- Defaults taken in P4a: O-128 .. O-146.

## Findings and open questions

- [findings/](findings/) — audit results of the original code (F-NNN).
- [open_questions/](open_questions/) — work items that are not owner questions.
