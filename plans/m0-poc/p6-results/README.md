# P6 — PoC results

**Goal.** One report the owner can decide from.

## Deliverables

- Refactored, instrumented library and configurable `mdp_peer` (P1).
- Automated benchmark suite and environment scripts (P3).
- Three performance baselines: original (packets/s only), unoptimized, minimally
  optimized — each with environment fingerprint and the command that retakes it.
- TCP vs MDP report: throughput, latency, loss resilience, scalability curves;
  crossover points; where MDP loses and why.
- Bottleneck list and **estimated optimization headroom** (what profiles say is
  left, with the evidence, not a promise).
- Per-hypothesis outcomes for those the PoC could test (H1, H4, H5 and partly
  H3, H8 of `ideas/ideas.md` §6): supported / not supported / not tested.
- Prioritized roadmap for the next milestone, proposed to the owner (the owner
  rules; findings are not requirements).
- The primary workload leads the report: 4 KiB request/response numbers
  ([Q-013](../../decisions/Q-013-primary-workload.md)) and, per gap of `../../protocol-goals.md`, the row that shows
  it, from which the owner sets the targets of later milestones.

## Work

1. Assemble `report/`: numbered pages (`NN-name`), figures as source + rendered
   file with source hash, tables generated from `results/` by `--check`ed
   generators, every claim with its command or test.
2. Open items move to `../../roadmap.md`; the follow-up list per R-7 items
   (what the PoC suggests for io_uring, zero-copy, multithreading) is a
   proposal section only.
3. Reconcile `README.md`/`docs/` with the final state; re-run the release-voice
   and link checks.
4. Milestone close: declare which phase folders stay (default: M0's are deleted
   once the report is accepted, since the report cites results, not plans) and
   re-aim references first.

## Exit criteria

Owner accepts or revises the report; M0 exit criteria met; STATUS updated;
open items in the roadmap.
