# P4-S11 — The benchmark suite: collection

**Goal.** `./run_benchmarks.sh run` takes all the data of S1-S9 by itself and leaves it in files.

## Work

1. **`tools/bench/suite.py`** with `preflight`, `plan`, `run`, `check`, the manifest parser (`tools/bench/suite.toml`), the
   state file and resume logic, the load check before each item, the per-item log under the data directory, and the
   exit statuses of S10. It calls the existing runner, `baseline.py`, `validate.py`, `ceilings.py` and `noise.py`
   as they are; no measurement code is rewritten.
2. **Every item of the inventory is in the manifest**, the S1/S2 steps (environment capture, calibrations, noise) and
   the S8 profiling jobs included: the profile jobs become scripts (`tools/profile/`: `perf record` per thread,
   `perf stat` counters, allocation counts from the counting build, lock contention where permitted, syscall counts), each
   taking one configuration as its argument and leaving raw data plus the command line in the data directory.
3. **Order and rules** from S10; the item `noise` runs before the sweeps that quote it, the profile items run after the sweeps
   whose limits select them. A coverage test compares the manifest with `tools/bench/sweeps/COVERAGE.md`: a `ready` sweep
   that is in no item fails the gate; an item that names a missing sweep file fails it.
4. **Environment-dependent items** are attempted only when `preflight` found their state; otherwise they are recorded
   `not run (environment not confirmed)` with the command to run them, and a later `run` over the same data directory picks
   them up once the owner's cycle was done (resume). The suite never runs a command that needs root.
5. **Drift guard**: a short reference point (a calibration run) is repeated at the start and at the end of the suite; the
   difference is recorded and the report states whether the machine drifted beyond the noise bound during the run.
6. **Tests**: the manifest parser, the planner, resume (kill after item k, re-run), a failing item, a not-run item, the
   dirty-tree refusal, the manifest-hash refusal, the coverage check, and a whole `smoke` run on the fixtures of
   `tests/bench/fixtures` (fake peers, tiny durations) that finishes inside a gate step; no test reads a clock for a verdict.

## Files in scope

`run_benchmarks.sh`, `tools/bench/suite.py`, `tools/bench/suite.toml`, `tools/bench/lib/suite_*.py`, `tools/profile/`,
`tests/bench/`, `tools/check_gate.sh`/`run_tests.sh` (the smoke run and the coverage check as gate steps).

## Exit criteria

- `./run_benchmarks.sh plan` lists every item; `run --profile smoke` completes on fixtures and leaves a data directory
  that `check` accepts; killing it halfway and running again finishes it without repeating finished items;
  the gate has the coverage check and the smoke run.

## Sweeps after the last edit

Full gate and the heavy suite on the last commit. The full suite is not run in the gate (CI verdicts never read a clock).
