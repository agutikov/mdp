# P4-S11 — The benchmark suite: collection

**Goal.** `./run_benchmarks.sh run` takes all the data of S1-S9 by itself and leaves it in files. The design is [suite-design.md](suite-design.md) (S10); the manifest
[tools/bench/suite.toml](../../../tools/bench/suite.toml), its parser and the text of `plan`, `check` and `preflight` ([tools/bench/lib/suite_manifest.py](../../../tools/bench/lib/suite_manifest.py)) and the
[inventory](suite-inventory.md) with its checks exist; S11 builds on them and adjusts the manifest where building shows it wrong (`tools/bench/suite_inventory.py --check` then says what else moves).

## Work

1. **`tools/bench/suite.py`** with `preflight` (the readings of design section 2, the readiness of each `needs` by the runner's own read-back `run.py SWEEP --dry-run`), `plan`, `run`, `check` (the manifest parser, `plan`/`check`/`preflight` texts
   and the exit statuses are S10's and are called, not rewritten), the state file (`suite.json`, written after every item) and resume logic, the load seen before each item (recorded, the runner flags a neighbour per run), the per-item
   log under the data directory, flagged runs set aside once and retaken, a failed item run once more. It calls the existing runner, `validate.py`, `profile.py`, `eviction_probe.py` as they are; no measurement code is rewritten (`ceilings.py`,
   `noise.py` and the other readers belong to the report phase, S12).
2. **Every item of the inventory is in the manifest** (S10 wrote it, see `suite-inventory.md`), the S1/S2 steps (environment capture, validation, noise takes) and the S8 profiling jobs included. The profile jobs are already scripts
   (S8: `tools/profile/profile.py run JOB --out DIR`: `perf stat` and `perf record` per thread, allocation counts from the counting build, `strace` counts, the command line in the folder; lock contention and kernel-side samples need root and stay out);
   S11 adds the items, the selection rule of `[rule.profile_selection]` (the data of this run decides which points get an `auto-` job) and the data directory. `env-capture`'s commands are the read-only ones of `results/env.md` sections 1 to 4 (the manifest lists them).
3. **Order and rules** from S10 (checked by the manifest parser): the noise takes B and C run right after the reference sweeps they repeat (collection reads no bound: the bound is derived in the report phase), the profile items run after
   the sweeps whose limits select them, `drift-start` first and `drift-end` last. A coverage test compares the manifest with `tools/bench/sweeps/COVERAGE.md`: a `ready` sweep
   that is in no item fails the gate; an item that names a missing sweep file fails it.
4. **Environment-dependent items** are attempted only when `preflight` found their state; otherwise they are recorded
   `not run (environment not confirmed)` with the command to run them, and a later `run` over the same data directory picks
   them up once the owner's cycle was done (resume). The suite never runs a command that needs root.
5. **Drift guard**: the items `drift-start` and `drift-end` (the framed TCP baseline at 64 B and 1 KiB of `msgsize_iops`, three repeats, into `drift/start` and `drift/end`); the report phase (S12) states whether the machine drifted beyond the noise bound.
6. **The runner's smoke override**: `tools/bench/run.py --smoke` (about a second per run, one repeat, every run flagged `smoke_override`, never eligible); the items' `smoke` entries select what runs under `--profile smoke`.
7. **Tests** (the manifest parser, the planner texts, `check` and the coverage of the sweep files are S10's, `tools/selftest_suite_design.py`, and stay in the gate): resume (kill after item k, re-run), a failing item, a flagged run set aside and retaken, a not-run item, the
   dirty-tree refusal, the manifest-hash refusal, `--redo`, and a whole `smoke` run on the fixtures of
   `tests/bench/fixtures` (fake peers, tiny durations) that finishes inside a gate step; no test reads a clock for a verdict.

## Files in scope

`run_benchmarks.sh`, `tools/bench/suite.py`, `tools/bench/suite.toml`, `tools/bench/lib/suite_*.py`, `tools/bench/run.py` and `lib/runner.py` (`--smoke`), `tools/profile/` (only what the items need),
`tests/bench/`, `tools/check_gate.sh`/`run_tests.sh` (the smoke run and the coverage check as gate steps).

## Exit criteria

- `./run_benchmarks.sh plan` lists every item (the committed manifest's output is the worked example of the design); `run --profile smoke` completes on fixtures and leaves a data directory
  that `check` accepts; killing it halfway and running again finishes it without repeating finished items;
  the gate has the coverage check (already there: `tools/selftest_suite_design.py`) and the smoke run.

## Sweeps after the last edit

Full gate and the heavy suite on the last commit. The full suite is not run in the gate (CI verdicts never read a clock).
