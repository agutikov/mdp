# P6-S8 — Reconcile the product and run every check

**Goal.** The product text matches the final state and the report's claims are all enforced.

## Work

1. `README.md` and `docs/` against the optimized build: current-state wording only (no plan ids, no history, no
   banners); generated pages `--check`ed; `docs/README.md` table lists every page.
2. Release voice and the report's link check green; `report/retake.md` run row by row on the final tree: each
   command exits 0 and reproduces its table (the sweeps themselves are not re-run here; the tables are regenerated
   from the committed summaries).
3. The three variants reproducible from commits: `tools/build_original.sh`, `tools/bench_build.sh` at the baseline
   and at the optimized commit print the build ids the report names.
4. Full gate, heavy suite, mutation build: one final pass; results into `plans/STATUS.md`.

## Files in scope

`README.md`, `docs/`, `report/`, `plans/STATUS.md`.

## Exit criteria

- Gate, heavy suite, mutation build, release voice, generators and the report checks green on one commit; the
  build ids named by the report reproduce.

## Sweeps after the last edit

Full gate and the heavy suite on the last commit.
