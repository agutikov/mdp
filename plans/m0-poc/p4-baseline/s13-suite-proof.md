# P4-S13 — The benchmark suite: proof

**Goal.** One real, unattended run of the whole suite reproduces what the manual stages found; the suite is then the
way P4 is retaken.

## Work

1. **State**: preflight at its best the host allows: the `performance` governor and the owner's environment cycle if the
   owner has done them (O-060, O-067, O-091: the commands are in the report of P3; the suite only reads them). Otherwise the whole run is
   labelled "orientation only" in every file and the rows that need the cycle are `not run`.
2. **One run**: `./run_benchmarks.sh` from nothing to the final report, on the frozen baseline build of S9, without
   intervention (an item that fails is recorded and the run goes on). Nothing else heavy runs on the host.
3. **Agreement with the manual P4**: `compare` of this data directory with the numbers the stages S1-S9 committed
   (`results/` as taken then): every point inside the noise bound, or listed with the reason (a different governor,
   a fixed finding, the drift guard). Differences that are not explained are findings first (register, witness).
4. **Coverage**: `check` accepts the data directory; the report's sections map to S1-S9; the not-run list equals the one
   of the manual stages.
5. **Idempotence**: `report` run twice on the directory gives the same bytes; a second `run` on the same directory
   does nothing (all items done); a `run` after the owner's cycle only takes the previously skipped items.

## Files in scope

`results/`, `plans/m0-poc/p4-baseline/suite-proof.md`, defects found in `tools/` (findings first).

## Exit criteria

- The proof page lists the command, the build, the state label, the preflight output, the item outcomes, the comparison
  with the manual results and what it says about each difference; the suite's report is committed in `results/`.

## Sweeps after the last edit

The proof run is the sweep; the gate if tooling changed.
