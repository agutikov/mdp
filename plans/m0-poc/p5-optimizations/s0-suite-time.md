# P5-S0 — The full suite pass inside the owner's budget

**Goal.** The full pass of the benchmark suite fits the owner's budget (4 h at most, 2 h as the target,
[O-127](../../owner-ledger.md)) with its coverage kept, so that P5-S1 can take the baseline with it. Owner's ruling
R-36: "first cut the fixed cost per run, drop runs the report never reads, and stop repeating a point once its
spread is inside the noise bound. These keep the coverage. Consider a smaller core tier only if that still isn't
enough."

## Work

1. **Where the pass goes**: the computed bound of `./run_benchmarks.sh plan` taken apart into windows, fixed cost
   per run, profile jobs and the rest (`python3 tools/bench/suite_cost.py bound`, `measure`); the figures and the
   commands go to the suite design page.
2. **Design before building** (CLAUDE.md): the manifest keys, `suite.json` fields and report text of steps 4 and 5
   shown with computed answers (which runs are taken for a point whose spread settles early, late and never) before
   code.
3. **Fixed cost per run** cut. What a run records and every verdict stay as they are.
4. **Runs the report never reads** dropped. "Never read" is the output of a check over the report's own sources
   (`sources.json`, the readers, the noise takes, the drift guard, `compare`), not a reading; the check then holds
   that no such run comes back.
5. **Adaptive repeats**: a point stops being repeated once its spread is inside the noise bound. The design fixes
   the smallest number of repeats (R-4), the largest, which bound is used while the takes that derive it are being
   collected, and how a point that never settles is shown. The stop rule is a pure function of the runs taken, so a
   resumed pass decides the same.
6. **Budget**: the new computed bound at the worst case (every point at the largest number of repeats) and the
   expected one from the committed spreads, both printed by `plan`.
7. **Core tier**, only if the bound is still above the budget after 3 to 5: its contents, what `all` would no longer
   cover and the bound of each tier go to the owner ledger, and the owner decides. No tier is built before that.

Lanes for results (option 4 of O-127) are not in this stage: the full scale keeps refusing `--jobs` above 1.

## Files in scope

`tools/bench/` (suite, runner, manifest, guide), `tests/bench/`, `tools/selftest_suite_design.py`,
`plans/m0-poc/p4-baseline/suite-design.md`, `plans/`.

## Exit criteria

- Every sweep file, profile job, `results/` table and BL row still has a producer
  (`tools/bench/suite_inventory.py --check`, `tools/bench/sweeps/` `coverage.py --check`,
  `tools/bench/annotations_coverage.py --check`).
- `./run_benchmarks.sh plan` prints the full pass's bound; it is inside 4 h and a gate test holds it there, or the
  remainder and the core-tier question are in the ledger.
- The stop rule of the adaptive repeats and the check of step 4 have self-tests that fail on a seeded case; `report`,
  `check` and `compare` work on a directory with points of different repeat counts; no gate step reads a clock.

## Sweeps after the last edit

Full gate; the smoke profile from nothing to the report; `suite_cost.py measure` once more (by name, with the host
state recorded). The full pass is P5-S1's.
