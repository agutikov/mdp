# P3-S4 — Runner

**Goal.** One command runs a sweep end to end with environment checks, pinning, collectors, warm-up, drain and verdicts; a run without its fingerprint and verdicts is not a result.

## Work

1. `tools/bench/run.py <sweep>`: bring up peers with `taskset`/`--cpu-*` pinning, start collectors (P2-S4), warm up, measure, drain, tear down; refuses to start when `env check` fails or the governor does not match; kills children on any error.
2. `runs/<sweep>/<run-id>/` git-ignored: raw outputs, `run.json`, `series.csv`, collector logs, fingerprint, verdicts; run ids content-addressed by (sweep, variant, value, repeat, commit).
3. Eligibility flags set automatically: verdict failed, collector missing, governor wrong, dirty tree, build type not release, unexpected netem state, noisy neighbour (load average over threshold at start).
4. Resumable: re-running skips complete runs; interrupted runs are marked incomplete.
5. Dry-run mode prints commands; `--only variant=…` for debugging.

## Files in scope

`tools/bench/run.py`, `tools/bench/lib/`, `tests/bench/`.

## Exit criteria

- A loopback sweep (message size, 3 repeats) runs twice and agrees within the sweep's declared spread; a deliberately broken peer produces an ineligible run; killing the runner leaves no stray processes.

## Sweeps after the last edit

Gate (unit tests of planner/eligibility with fake peers); the loopback sweep twice (outputs pasted).
