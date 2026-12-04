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

## As built

- **Guide**: [tools/bench/README.md](../../../tools/bench/README.md), "The benchmark suite" (ten sections, written for the owner who runs it by hand; the file's other sections stay). Its fenced commands are marked `guide-test` (run), `guide-owner` (parsed by the suite's own argument parser: the full run, a root step, the owner's files) or `guide-root` (the manifest's `[[root_step]]` commands, verbatim).
- **Gate step** `python3 tests/bench/test_suite_guide.py` ([tests/bench/test_suite_guide.py](../../../tests/bench/test_suite_guide.py)): runs the `guide-test` blocks on the fixtures of `tests/bench/test_suite.py` (`preflight`, `plan`, `all --profile smoke`, `check`, `run --resume`, `compare`, `--reference`, a second build under `--label`); an unmarked block with a `./run_benchmarks.sh` line fails; every subcommand must be shown; no clock. Deviation from the brief: the stand-in peer of the fixtures writes no run record, so `report DATA --check` of the guide is run on the made-up directory of `tests/bench/make_suite_fixture.py` (the same line on a real smoke run is in [suite-proof.md](suite-proof.md) section 2).
- **Coverage table**: `python3 tools/bench/coverage.py` writes a last column in [COVERAGE.md](../../../tools/bench/sweeps/COVERAGE.md) (the suite items of each sweep file, with what an item that is not run needs) and `--check` fails for a ready file that no item runs.
- **Close and hand-off**: [README](README.md) "Close (S14)"; [report.md](report.md) names `./run_benchmarks.sh all --reference ...` as its regeneration; STATUS; ledger O-121; the milestone's "From P4"; P5-S1, P5-S12, P6-S1 and the two READMEs name the suite and `compare`.
- **Owner's steps left**: the full suite run (O-120) and the acceptance of report.md. Not claimed done.
