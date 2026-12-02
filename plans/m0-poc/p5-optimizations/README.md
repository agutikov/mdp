# P5 — Minimal isolated optimizations

**Goal.** Local, measurable improvements without architectural or protocol
changes (R-6); keep only what measurements support (R-5). Same threads, same
`sendmmsg/recvmmsg`, same wire format (Q-001, R-7). Read with the owner's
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
4. Implement behind the existing interface on its own branch; behaviour
   **invariant**: the property and integration tests of P1/P2 pass unchanged and
   the delivered set/bytes are identical against the unoptimized build on the
   same seeded scenarios (oracle from P1).
5. Re-run the affected P4 sweeps (all, if the change is global) on the same
   environment fingerprint; compare against the unoptimized baseline with the
   P4 noise bound.
6. Keep if supported (effect > noise on the target metric, no regression beyond
   noise on others, complexity noted); otherwise revert and record the negative
   result in `evaluation/` (negative results are results).
7. One bottleneck at a time; merge, then re-profile before choosing the next.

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
