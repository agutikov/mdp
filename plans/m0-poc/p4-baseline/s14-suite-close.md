# P4-S14 — Close the suite

**Goal.** The owner can run the whole baseline, and any later build, from the guide alone.

## Work

1. **Guide** `tools/bench/README.md` (suite section): what the suite does, `preflight`/`plan`/`run`/`report`/`check`/`compare`,
   the data layout, how to read the report, how to run it on another build (P5, P6: `--variants`, `compare`), what is
   not in it and why, the owner-run commands that turn skipped items on. Shown with the dry run (`plan`) and the
   `smoke` run so that the guide is true because its commands are run by a test.
2. P4 is closed with the suite as its last product: [README](README.md) exit criteria, the report of P4 (S9) names the
   command that regenerates it; `plans/STATUS.md`; the owner ledger (what the suite does on a non-confirmed host,
   where the annotations live); open items up to the milestone; the coverage table says which sweeps the suite runs.
3. **Hand-off to P5/P6**: P5-S1 uses the suite for the baseline re-take and `compare` for every delta (`run --variants unoptimized --label <name> --peer <path>` on the new build, `compare` against the baseline directory or `results/`; design section 7); P6-S1 is the suite run
   on the final builds. Their briefs are updated to say so.
4. Full gate and the heavy suite once on the last commit.

## Files in scope

`tools/bench/README.md` (the guide has a suite section; the file's other sections stay), `plans/`, `run_tests.sh` (steps already added in S10/S11/S12).

## Exit criteria

- The guide's commands are run by a gate test; the P4 README exit criteria are evidenced; the P5 and P6 briefs name the suite.

## Sweeps after the last edit

Full gate and the heavy suite on the last commit.
