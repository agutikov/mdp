# P6 — PoC results

**Goal.** One report the owner can decide from.

## Deliverables

- Refactored, instrumented library and configurable `mdp_peer` (P1).
- Automated benchmark suite (P4-S10 to S14: `./run_benchmarks.sh`, guide in `tools/bench/README.md`), benchmark infrastructure and environment scripts (P3).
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

## Stages

| Stage | Brief | Output |
| --- | --- | --- |
| [S1 Final measurement pass](s1-final-measurements.md) | The benchmark suite (`./run_benchmarks.sh`) run on the final builds: every published sweep re-taken once, for `unoptimized-peer` and `optimized` (and the original where it applies), on the confirmed environment; or labelled orientation; `compare` with the P4 and P5 directories. | `results/suite/` directories, `results/` final, fingerprint |
| [S2 Report skeleton](s2-skeleton.md) | `report/` layout, table and figure generators with `--check`, the re-take index, the link check. | `report/`, generators |
| [S3 Primary workload and gaps](s3-primary-workload.md) | The lead page: 4 KiB request/response, the row per gap of the protocol goals, the three variants. | pages `01`-`03` |
| [S4 TCP vs MDP](s4-tcp-vs-mdp.md) | Curves and crossovers versus message size, MTU, loss, RTT, peers, cores; where MDP loses and why. | pages `04`-`06` |
| [S5 Hypotheses](s5-hypotheses.md) | H1, H4, H5 and partly H3, H8: supported / not supported / not tested, each with its evidence. | page `07` |
| [S6 Bottlenecks and headroom](s6-bottlenecks-and-headroom.md) | Bottleneck list with profiles, headroom estimate, protocol limitations as the findings register shows them. | page `08` |
| [S7 Roadmap proposal](s7-roadmap.md) | Prioritized next-milestone proposal, the R-7 follow-ups as a proposal section, open items to the roadmap. | page `09`, `roadmap.md` |
| [S8 Reconcile](s8-reconcile.md) | `README.md` and `docs/` against the final state, release voice, the report's link check, every number's command run. | clean checks |
| [S9 Review and close](s9-close.md) | The owner reads and accepts or revises; M0 exit criteria checked; phase folders deleted after references are re-aimed. | M0 closed |

Entry condition: P5 closed (its report and the `optimized` build id exist). The report is read as results only if the
measurement state is confirmed (AC, `performance` profile and governor, the environment cycle O-067): S1 says which
rows are, and anything else is labelled in every place it appears.

## Work

1. Assemble `report/` (top level of the repository, so that it survives the deletion of the phase folders; see S2): numbered pages (`NN-name`), figures as source + rendered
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
