# P5 — Minimal isolated optimizations

**Goal.** Local, measurable improvements without architectural or protocol
changes (R-6); keep only what measurements support (R-5). Same wire format and
`sendmmsg/recvmmsg` (Q-001, R-7); the threads may be split within a context by R-26 and O-104 (S5-S6). Read with the owner's
general ruling R-22: "we are optimizing throughput, if we can make some
machinery cheaper - do it"; a candidate that changes the wire or the API still
waits for its own ruling (as O-036 did).

## Method (one candidate = one stage-sized unit)

1. Pick the next bottleneck from the P4 ranked list (never from intuition).
2. Write the candidate's brief: hypothesis, expected effect, files in scope,
   the sweep files that must move and the ones that must not.
3. Microbenchmark the alternatives in isolation (`tools/microbench/`, one
   executable per area, same interface for each candidate, realistic key and
   size distributions taken from P4 runs, not uniform random).
4. Implement behind the existing interface (commits on `devel`, one delta per commit group); behaviour
   **invariant**: the property and integration tests of P1/P2 pass unchanged and
   the delivered set/bytes are identical against the unoptimized build on the
   same seeded scenarios (oracle from P1).
5. Re-run the affected P4 sweeps (all, if the change is global) on the same
   environment fingerprint with the benchmark suite (`./run_benchmarks.sh run --variants unoptimized --label opt-<area>-<n> --peer <path>`, then
   `./run_benchmarks.sh compare <new directory> <baseline directory>`; guide: [tools/bench/README.md](../../../tools/bench/README.md), "The benchmark suite");
   compare against the unoptimized baseline with the P4 noise bound.
6. Keep if supported (effect > noise on the target metric, no regression beyond
   noise on others, complexity noted); otherwise revert and record the negative
   result in `evaluation/` (negative results are results).
7. One bottleneck at a time; merge, then re-profile before choosing the next.

## Stages

| Stage | Brief | Output |
| --- | --- | --- |
| [S0 Suite time](s0-suite-time.md) | R-36: the full pass of the suite inside the owner's budget with its coverage kept (fixed cost per run, runs never read, adaptive repeats). | Suite changes |
| [S1 Setup](s1-setup.md) | Baseline freeze, harness-side costs removed and the baseline re-taken with the benchmark suite (`unoptimized-peer`; `compare` is the delta tool of every later stage), microbenchmark harness, invariance command, interleaved A/B comparison, the keep rule. | Tools; baseline rows |
| [S2 Candidates](s2-candidates.md) | Candidate briefs from the P4-S8 ranked list only (the decomposition of S5-S6 is judged on the same list); assignment to slots; wire/API/dependency candidates become ledger rows. Plans only. | `candidates/`, ordered slot list |
| [S3 One confirmation](s3-one-confirmation.md) | W-4: the second confirmation removed, `delivered` named (Q-014, R-24). First: it changes every later profile. | `opt-confirm-1` |
| [S4 Sender scheduling](s4-sender-scheduling.md) | W-3: small messages between the blocks of large ones (R-23), judged on the mixed row. | `opt-sched-1` |
| [S5 Decomposition design](s5-decomposition-design.md) | How the work is split between threads: roles (receive / handle, schedule / transmit, timers) and workers of one role; diagrams of now and of the options; arithmetic from the profiles; the chosen option as a decision (R-26). | Decision record, diagrams |
| [S6 Decomposition implementation](s6-decomposition-implementation.md) | The chosen split behind configuration whose default is the current layout; measured at equal CPU budget. | `opt-thread-n` |
| [S7 Memory and copies](s7-memory-and-copies.md) | Slot: allocations, copies, pools, allocators by preload. | `opt-mem-n` |
| [S8 Windows and lookup](s8-windows-and-lookup.md) | Slot: node-based windows, id and peer lookup, queues. | `opt-window-n`, `opt-lookup-n` |
| [S9 Synchronization](s9-synchronization.md) | Slot: locks, atomics, counters, clock reads (after S6: the thread layout decides which locks matter). | `opt-sync-n` |
| [S10 Scheduling and batching](s10-scheduling-and-batching.md) | Slot: idle sleep (F-008), batch sizes including the receiver's slot count, budgets. | `opt-sched-n` |
| [S11 Build flags](s11-build-flags.md) | Slot: `-O3`, LTO, `-march=native`, allocators as separate rows. | Rows, recommendations |
| [S12 Assemble](s12-assemble.md) | `optimized` variant, per-delta table (alone and cumulative), full re-take, headroom, report. | `report.md`, `results/p5/` |

S7-S11 are slots: [S2](s2-candidates.md) fills them from the profiles of P4-S8, drops the ones with nothing supported
and may add one. One candidate is one unit of work inside a slot (method below). After every kept delta the profile
is re-taken before the next candidate is chosen (step 7), so the order inside a slot is provisional.

## Keep or revert (written before any number is seen)

- Kept only if: the effect on the target metric exceeds the noise bound (`results/noise.json`: the class bound or a
  listed point's own) on interleaved A/B runs; no must-not-move row regresses beyond that bound; invariance passes
  (delivered set, bytes, verdicts); the complexity is noted in one paragraph. While the environment state is
  "orientation only" (O-100) the effect must exceed twice the bound, and S10 re-decides on a confirmed state.
- A result inside the bound is a negative result: reverted, with a file under `evaluation/` (hypothesis, numbers,
  why). Negative results are results (R-10).
- Always must-not-move: delivered set and bytes, verdicts, `bounded_memory`, latency tail of the primary workload
  (unless it is the target), the gate (TSan included).
- A change to the peer changes the baseline: the unoptimized library is re-measured with it (S1).
- Wire format, API and new dependencies are not part of a candidate's authority: a candidate that needs one stops
  at a ledger row (R-22 asks for cheaper machinery, not for a protocol change by default).
- Commits are on `devel` (owner's instruction), one delta per commit group, each with its own named delta and
  before/after table; a reverted candidate leaves only its `evaluation/` file.

## Candidate catalogue (order set by P4, not by this list)

| Area | Candidates |
| --- | --- |
| Peer lookup | `std::map`, `std::unordered_map`, flat hash map, radix/prefix trie |
| Message id lookup | `std::map`, JudyL, radix trie, B-tree |
| Confirmation tracking | Judy1, bitmaps, interval sets, sliding-window bitsets |
| Queues | `std::list`, `std::deque`, vector-based, ring buffers |
| Allocators | glibc, jemalloc, tcmalloc, mimalloc (via `LD_PRELOAD` first, linking later) |
| Memory management | `std::pmr`, object pools, buffer reuse, preallocation |
| Copies | remove avoidable copies, reuse `iovec` buffers (not a zero-copy redesign) |
| Ownership | fewer `shared_ptr` copies and refcount traffic |
| Synchronization | smaller lock scope, fewer locks and atomics |
| Batching | batch sizes of existing `sendmmsg/recvmmsg` |
| Scheduling | sleep intervals (F-008) and processing budgets |
| Build | `-O2`/`-O3`, LTO, `-march=native` (reported as separate rows) |
| Sender scheduling | small messages between the blocks of large ones (protocol-goals W-3, in M0 by O-037/R-23; judged on the Q-013 mixed row) |
| Confirmations | one confirmation per message: the second confirmation and its repeats removed, `received_by_peer` named `delivered` ([Q-014](../../decisions/Q-014-delivered-is-received.md), O-036 ruled, protocol-goals W-4) |

Measured input from P1a-A2: [performance-issues.md](../open_questions/performance-issues.md)
lists every cost found in the current build with a proposal and its evidence
(ids S-, R-, P-, A-, K-); the largest are the node-based windows (S-1, R-1), the
per-peer mutex (R-6) and the delivered-entry repeats (R-2: removed with the
second confirmation, Q-014; O-032 superseded). The send side's two iovecs per datagram is item 2 of
[Q-010](../../decisions/Q-010-buffer-layout.md). The comparison script with the
original is `tools/compare_original/run.py` (release builds through
`tools/bench_build.sh`).

Third-party dependencies (Judy, allocators) are optional build features,
detected, never required for the gate.

## Variants and naming

`unoptimized` (end of P1) stays reproducible by commit; each kept change is a
named delta (`opt-<area>-<n>`); the `optimized` variant is their cumulative sum,
and a per-delta table (alone vs cumulative) is part of the P5 report so the
interactions are visible.

## Exit criteria

Every kept change has: microbenchmark, before/after sweeps with spread,
invariance evidence, and a one-paragraph reason; every rejected candidate has a
negative-result file; headroom estimate (what remains per the profiles) written.
