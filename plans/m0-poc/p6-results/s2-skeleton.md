# P6-S2 — Report skeleton, generators, checks

**Goal.** The report is generated where it states numbers and checked where it states anything else, so it cannot
drift from `results/`.

## Work

1. **Layout** `report/` (top level; a row in the Locations table of `CLAUDE.md` in this stage): `README.md` (reading
   order, one paragraph per page), numbered pages `NN-name.md`, `figures/` (source and rendered file, the render
   stamped with the source hash; diagrams are files, never ASCII art; formulas in TeX), `tables/` (generated).
2. **Generators** `tools/gen_report_tables.py` and `tools/gen_report_figures.py`: tables and plots from `results/`
   (and the per-delta table of P5); `--check` fails when a generated file differs; both listed in
   `tools/generators.list`. Hand-typed numbers in pages are allowed only inside an `<!-- number: <command> -->`
   marker whose command the check re-runs against the tables (an exact number carries the command that re-takes it).
3. **Re-take index** `report/retake.md`: one row per published number or table, the command that re-takes it and
   the sweep file; generated from the same data.
4. **Link check** `tools/check_report.sh` (the repository has none): every relative link resolves; the report
   cites `results/`, `docs/`, `plans/decisions/`, `plans/rulings.md` and the findings register, and **no** phase
   folder (`p1-...` to `p6-...`), because those are deleted at the close; it is a gate step (`tools/check_gate.sh`
   keeps the gate a superset of CI).
5. **Voice**: the report states results in the present tense of the measured build, names the build ids, and
   keeps process out of the prose; plan ids appear only in the section that maps hypotheses and rulings.

## Files in scope

`report/`, `tools/gen_report_*.py`, `tools/check_report.sh`, `tools/generators.list`, `run_tests.sh`, `CLAUDE.md`
(locations row).

## Exit criteria

- Generators and the link check are green with a stub page per section; each fails on a seeded wrong table, a dead
  link and a link into a phase folder (tests).

## Sweeps after the last edit

Full gate.
