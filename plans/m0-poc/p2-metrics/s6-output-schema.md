# P2-S6 — Run output schema

**Goal.** One versioned schema for run summary, time series and verdicts; units and meanings generated, not hand-written.

## Work

1. Merge peer summary, library stats, collector output, fingerprint and verdicts into one run record (`run.json`) plus `series.csv`; schema file under `docs/` generated from one source (X-macro/Glaze reflection) with `--check`.
2. Column/field documentation generated: unit, definition link into `docs/metrics/`, "valid on one host only" flags (one-way times).
3. Validators: Python (stdlib) `tools/validate_run.py` used by P3's runner; Glaze/C++ side round-trip test.
4. Backward compatibility is not required (one user); old runs are not migrated.

## Files in scope

`src/peer/`, `docs/`, `tools/gen_run_schema.py`, `tools/validate_run.py`, `tests/`.

## Exit criteria

- Real runs from the scenario table validate; unknown or missing fields fail validation; docs `--check` passes.

## Sweeps after the last edit

Gate; validate every scenario-table output.
