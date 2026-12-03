# P4-S10 — The benchmark suite: design

**Goal.** Owner's ruling R-27: one start point that runs every benchmark of S1-S9 one after another, stores all
data in files, and then runs scripts that turn the data into the final report: the automated P4. This stage
designs it from what S1-S9 actually did; the next stages build, process and prove it.

## Work

1. **Inventory.** From the stage pages (`s1-results.md` ... `s9`), `results/`, `tools/bench/sweeps/COVERAGE.md` and
   the commands each page names, list **everything that was measured or derived**: the environment capture and
   ceilings (S1, S2), the noise floor and the validation runs (S1), every sweep (S2-S7), the not-run rows with
   the commands that run them, the profiling jobs (S8), the derived tables (crossovers, comparisons, noise
   statements, bottleneck ranking). The inventory is a table in `p4-baseline/suite-inventory.md`: item, stage it came
   from, command that took it, what it needs (nothing / owner's root cycle / `perf` permissions / a second host),
   the data it leaves, the table or section of the report that reads it.
2. **Entry point.** `./run_benchmarks.sh` (like `./run_tests.sh`), a thin wrapper of `tools/bench/suite.py` with
   the subcommands
   - `preflight`: reads, never changes, the state (AC, platform profile, governor, turbo, load, free disk, `perf_event_paranoid`,
     namespaces/netem readiness through `tools/env` read-back, the build) and prints it with the label every number will carry
     (`results` or `orientation only, <state>`), and the root commands that would turn skipped items on;
   - `plan`: the ordered list of items with their run counts and what each would leave (no times);
   - `run`: the collection phase (S11);
   - `report`: the processing phase (S12) over one data directory;
   - `check`: every item has data or an explicit outcome (`ran`, `failed`, `not run (environment not confirmed)` with
     its command); no silent gaps;
   - `compare A B`: two data directories side by side: the deltas against the noise bound (what P5 and P6 re-use);
   - with no subcommand: `preflight`, `run`, `report`, in that order.
3. **Manifest** `tools/bench/suite.toml`: the ordered items, each with its group (`env`, `baseline`, `mdp-size`,
   `mdp-loss`, `mdp-load`, `mdp-scale`, `mdp-recovery`, `profile`), its command (a sweep file, a validation, a profile
   job), its needs, and the report sections that read it. Order puts what later items read first (environment, noise
   bound, ceilings), then the sweeps, then the profiles of the configurations the sweeps flagged
   (S8 chooses its configurations from data: the manifest names a rule, e.g. "the point of each class with the lowest
   CPU headroom", and the suite evaluates it on the collected data; a fixed list is the fallback).
4. **Data layout and guarantees.** One data directory per suite run (`runs/suite-<build id>-<n>/`, git-ignored)
   with `suite.json`: build ids (commit hash, dirty flag, compiler, flags), the manifest hash, the preflight
   state, per item the outcome, the start and end clock readings and the run folders; raw runs of the runner inside.
   Sequential: one item at a time and nothing else heavy on the host (the suite checks load before each item and
   records what it saw); **resumable** (a re-run skips finished items and retries failed or not-run ones); a failed item
   is recorded and the suite goes on (the exit status says whether anything failed); a run with a dirty tree or a
   changed manifest hash does not resume into an old directory.
5. **Variants.** The set of variants is a parameter (`--variants unoptimized-peer,optimized,...`): P5 and P6 run the
   same suite on the optimized build and `compare` the two.
6. **Profiles of the run.** `--profile full` (the sweeps' own repeats, warm-up, duration: results), `--profile smoke`
   (tiny, for tests and for the gate: never results, labelled in every file; the same code path).
7. **Report design.** What is generated and what is curated: every number, table, plot, crossover, "within noise"
   statement, anomaly flag (bimodality, ineligible runs, spread above the bound), eligibility list and the
   ranking of bottlenecks is **generated** from the data with the rule written in the report; the analysis the
   stage pages wrote in words is kept as **annotations** (`tools/bench/annotations/`, one entry per row or finding id)
   that the report includes and that `check` fails on when the row they annotate no longer exists or its numbers moved beyond
   the bound they were written against.
8. **Out of the suite**: anything that needs the owner at the keyboard (root commands), a second host (O-005), or a
   drive (CLAUDE.md: ask first). They are listed by `preflight` with their commands, and their items say "not run".

## Files in scope

`plans/m0-poc/p4-baseline/suite-inventory.md`, `tools/bench/suite.toml` (a draft), `plans/`.

## Exit criteria

- The inventory covers every sweep, derived table and profile job of S1-S9 and every row of
  `results/` has an item that makes it (a script checks this: no table without a producer).
- The subcommands, the manifest format, the data layout, the exit statuses and the report's generated-versus-curated
  split are written with a worked example of `plan` and of `check` output.

## Sweeps after the last edit

None (design); release voice for the plan files.
