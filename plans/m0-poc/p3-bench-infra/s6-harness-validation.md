# P3-S6 — Validation of the harness

**Goal.** Known-answer checks prove the harness measures what it claims; a harness that cannot reproduce itself blocks P4.

## Work

1. Calibration: a trivial echo of known cost, a fixed-cost busy peer; the measured rate must match the known one within the stated error.
2. Netem read-back: configured loss vs observed drop fraction over N packets within a binomial bound.
3. Core placement from `/proc` (affinity honoured, SMT sibling not shared where the sweep says so).
4. Warm-up check: removing warm-up changes the number only when the system is not in steady state (shown with a long and a short warm-up).
5. Repeat stability: coefficient of variation per sweep point under the declared bound; noise floor measured (feeds P4-S1).
6. Report with checks and outputs; failures block P4 until understood.

## Files in scope

`tools/bench/validate/`, report in the phase folder.

## Exit criteria

- All checks pass or each failure has a finding with a witness and disposition.

## Sweeps after the last edit

The validation suite on the designated host (not in the per-commit gate: timing).
