# M0 — Preliminary proof of concept

Source of intent: [../ideas/ideas_phase0.md](../ideas/ideas_phase0.md) (kept
verbatim). Rulings: [../rulings.md](../rulings.md). Decisions
[Q-001](../decisions/Q-001-preserve-design.md) …
[Q-004](../decisions/Q-004-original-kept-as-tag.md).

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

Out (R-7): io_uring/AF_XDP/DPDK/RDMA, Seastar and coroutines, multithreading
redesign, full zero-copy, new congestion control, protocol redesign,
production readiness, Ceph integration.

## Phases

| Phase | Folder | One line | Depends on |
| --- | --- | --- | --- |
| P1 | [p1-refactor](p1-refactor/README.md) | Split, instance API, missing reliability, fragmentation, `mdp_peer` CLI, logs and stats | — |
| P1a | [p1a-refinements](p1a-refinements/README.md) | Libraries (CLI11, Glaze), peer auto-bind, throughput gap to the original, size model, checksum, buffer design note | P1 |
| P2 | [p2-metrics](p2-metrics/README.md) | Metric definitions, collection, integrity and correctness verification | P1 |
| P3 | [p3-bench-infra](p3-bench-infra/README.md) | Baseline peers, environment scripts, runner, collectors, reports | P2 |
| P4 | [p4-baseline](p4-baseline/README.md) | Unoptimized baseline measurements, TCP/UDP comparison | P3 |
| P5 | [p5-optimizations](p5-optimizations/README.md) | Isolated optimizations, one at a time, re-measured | P4 |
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

## Findings and open questions

- [findings/](findings/) — audit results of the original code (F-NNN).
- [open_questions/](open_questions/) — work items that are not owner questions.
