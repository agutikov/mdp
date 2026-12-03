# P4a-S6 — Close

**Goal.** The refactored tree is the new starting point of P5, with evidence that it is the same program, and
the phase's report.

## Work

1. **Equivalence**: the invariance scenarios (default configuration, S5's keys unset) against the P4 reference build (the commit the baseline ran on; both
   built by `tools/bench_build.sh`): same delivered sets, bytes and verdicts.
2. **Neutrality** (O-105): the primary-workload sweeps (4 KiB request/response, the `iops` class at 64 B / 1 KiB, one
   `bulk` size) on both builds, **alternating takes** so drift affects both; the difference against the noise bound of
   `results/noise.json`. Inside the bound: neutral. Outside it: reported, the items that explain it found
   (a bisect over the refactor commits with the same sweeps) and reverted or kept with the number stated. If the
   runner cannot name a second build of the same variant, adding that (a variant per build id) is part of this stage.
   Numbers carry the environment label (O-100).
3. Page `plans/m0-poc/p4a-code-review/report.md`: what was found by class, what was done, what was parked
   (ledger ids), the checks now in the gate with the command that runs each (including `tools/check_sizes.py --check`, S5), the neutrality table, the build id
   that P5 starts from; `plans/STATUS.md`; open items up to the milestone; the phase table of the milestone README.
4. Full gate, heavy suite, mutation build once on the last commit.

## Files in scope

`plans/`, `tools/bench/` (second build naming only), `results/p4a/`.

## Exit criteria

- Exit criteria 1-5 of the phase README evidenced by one command each; P5-S1 can name the build id it starts from.

## Sweeps after the last edit

Full gate and the heavy suite; the neutrality takes once more after the last code edit.
