# P3-S5 — Aggregation and reports

**Goal.** Raw runs become committed results tables and plots deterministically.

## Work

1. `tools/bench/report.py`: per point median, min/max, IQR, repeat count, ineligible runs listed not hidden; results tables under `results/<sweep>.csv|md`; summary pages per class (`iops`, `bulk`) that never share an axis.
2. Plots as source + rendered file with source-hash stamp (throughput vs parameter, latency–throughput curves, CPU efficiency, loss resilience); one rendering tool (matplotlib) pinned in `tools/requirements.txt`; outputs byte-identical for identical inputs (`--check`).
3. Comparison tables variant vs variant with ratio and spread; a ratio inside the noise bound (P4-S1) is printed as "within noise".
4. Environment fingerprint block at the top of every report page.

## Files in scope

`tools/bench/report.py`, `results/`, `docs`/report templates.

## Exit criteria

- Same raw runs → byte-identical results and plots (`--check`); an ineligible run never enters a median.

## Sweeps after the last edit

Gate (`--check` on committed example results).
