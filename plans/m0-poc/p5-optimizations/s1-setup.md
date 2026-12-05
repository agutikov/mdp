# P5-S1 — Set up: variants, microbenchmarks, invariance, decision rule

**Goal.** Everything a delta needs exists before the first delta: a frozen baseline, a way to measure a candidate
in isolation, a way to prove it changes nothing observable, a way to compare two builds fairly, and a rule for
keep or revert that is written before any number is seen.

## Work

1. **Baseline freeze.** Record the unoptimized build id (the P4 baseline commit, `plans/m0-poc/p4-baseline/report.md`) and
   check that `tools/bench_build.sh` at that commit reproduces it. The local tag `mdp-unoptimized` names it (R-37);
   the build of step 2 gets a tag of its own (`mdp-unoptimized-peer`). The
   runner accepts `variant=optimized` and `opt-<area>-<n>` once the tag `mdp-optimized` / the delta builds exist
   (the sweep-file parser check of P3-S3 stays).
   **Starting build** (O-105): commit `8f5e0745f9154e15814f23f6b54eb1ca8e83e628`, the final build of P4a. The later commits of that
   phase change no file the programs are built from, so the phase's last commit (local tag `m0-p4a-closed`) builds the same programs:
   `git diff --quiet 8f5e0745f9154e15814f23f6b54eb1ca8e83e628 m0-p4a-closed -- include src meson.build meson_options.txt`.
2. **Harness side first.** Costs in the benchmark peer itself (performance-issues A-3 pending records in a map per
   peer, A-4 timed waits on the closed-loop path) are part of every measurement, so they are removed before any
   library delta and the affected P4 rows are **re-taken on the unoptimized library with the new peer**: that
   build is the baseline all deltas are compared with (id `unoptimized-peer`), stated in every table. A peer
   change that moves a number is itself reported (before/after), not hidden.
3. **Microbenchmark harness** `tools/microbench/`: one executable per area (lookup, queues, allocation, copies,
   confirmation tracking), the same interface for every candidate of an area, inputs taken from P4 runs (id
   distributions, window sizes, message-size mix) and replayed, never uniform random. Output is the run-record
   style JSON; a microbenchmark number is never quoted as an end-to-end effect.
4. **Invariance harness.** For a build under test and the unoptimized build, on the same seeded scenarios (the
   scenarios of `tests/oracle/` and `tools/invariance/`, including loss through the filter, reordering,
   duplication, restart, stop): the delivered set, the delivered bytes (hashes) and the verdicts are identical
   (Q-003, CLAUDE.md "prove a change right by invariance"). One command; exit status is the answer.
5. **The suite**, as [S0](s0-suite-time.md) leaves it (P4-S10 to S14, R-27; the guide is [tools/bench/README.md](../../../tools/bench/README.md), "The benchmark suite", section 7; design [suite-design.md](../p4-baseline/suite-design.md) section 7): the baseline re-take and every later full re-take are suite runs, and the comparison of two builds is its `compare`; this stage adds only what the suite lacks (below), never a second way to run everything.
   * **Baseline re-take** (`unoptimized-peer`): build the tree after the peer change (`tools/bench_build.sh`), commit, then `./run_benchmarks.sh all --label unoptimized-peer --reference <the commit the annotations were written against> --peer <its mdp_peer>`. The baselines (`tcp_framed`, `udp_mmsg`) share the peer's payload, verifier and summary code, so a change there changes them too: when the peer change touches code the baselines share, the re-take is the full run (every variant); when it does not, `--variants unoptimized` takes the library's rows only and `compare` reads the baselines from the P4 directory. The directory is kept in `results/suite/` (guide section 10).
   * **The P4 baseline as the other side of every delta**: the owner's full run of the suite on the P4 build (O-120, [suite-proof.md](../p4-baseline/suite-proof.md) section 6; kept in `results/suite/<directory>/`) or, until it exists, the committed `results/` folder (the manual baseline, orientation only, two power states: `compare` leaves the points of another state out unless `--across-states`).
   * **Every delta**: `./run_benchmarks.sh run --variants unoptimized --label opt-<area>-<n> --peer <path>` on the delta's build (a `--group` or `--item` selection where the delta can move only part of the rows; the must-not-move rows are in the selection), `report DATA`, then `./run_benchmarks.sh compare DATA <baseline directory> --out <file>`: the delta table of the decision rule is read from it (exit 1 means a point outside the noise bound, not a failure).
5a. **A/B comparison in the runner.** Two builds are measured **interleaved, repeat by repeat, in one take** on one
   fingerprint, so drift cancels; `report.py` prints the delta, its spread and whether it exceeds the noise bound
   of `results/noise.json` (the class bound, or a listed point's own). If the runner cannot interleave variants,
   this stage adds it (with tests and a fixture).
6. **Decision rule, written down** (`p5-optimizations/README.md` "Keep or revert"): kept only if the effect on the
   target metric exceeds the noise bound, no row of the "must not move" list regresses beyond it, invariance
   passes, and the complexity is noted in one paragraph; a result inside the bound is a negative result.
7. **Environment state.** Each take records AC, platform profile and governor. While the governor is not
   `performance` (O-100), deltas are "orientation only"; the keep rule then needs the effect to exceed twice
   the bound, and the final decision of S10 is re-taken once the state is confirmed.

## Files in scope

`tools/microbench/`, `tools/bench/` (A/B), `tools/invariance/`, `src/peer/` (A-3, A-4 only), `tests/`,
`plans/m0-poc/p5-optimizations/`, `results/p5/` (baseline re-take).

## Exit criteria

- `tools/microbench/<area> --candidate <name>` runs for the areas S7-S11 will use; invariance command passes the
  unoptimized build against itself and **fails** against a seeded deliberately wrong variant (it can say no);
  the A/B take of the unoptimized build against itself reports every point within the bound.
- `unoptimized-peer` rows re-taken with the suite (`all` or `run --variants`, kept in `results/suite/`), before/after table of the peer change from `compare` against the P4 baseline.
- Decision rule, "must not move" list and "re-profile after each kept delta" step written in the phase README.

## Sweeps after the last edit

Full gate on the last commit; the heavy suite; the affected P4 sweeps once more after the last peer edit.
