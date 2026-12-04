# P4-S12 — The benchmark suite: processing and the final report

**Goal.** `./run_benchmarks.sh report <data dir>` turns the collected files into the final P4 report, by scripts, the
same way every time.

## Work

1. **`report` subcommand** and the scripts it calls, in the order the data needs them (the `[[derive]]` entries of the manifest are the list; the readers marked `new` are written here): eligibility and verdicts of every
   run; the noise bound re-derived from take A (the suite's own runs of the four reference sweeps) and the takes B and C (`tools/bench/noise.py`, which gains `--sweeps` so that take A is restricted to them) and used for every "within
   noise"; the tables and plots (`tools/bench/report.py`); ceilings and the baseline curves (S2); the MDP curves per class,
   MTU, loss and RTT, load, peers and cores (S3-S6); the recovery table (S7); the bottleneck ranking from the profile
   data (S8: per configuration the share by function and thread, classed by the rule in the manifest); the comparison tables against TCP and UDP with
   the crossover points **computed** (interpolated where the curves cross, with the interval); the hypotheses evidence tables
   (H1, H4, H5, partly H3 and H8: what each row shows against its stated test, "not tested" where the rows were not run).
2. **Anomaly detectors** (rules written in the report): bimodal points (as F-022 and F-030), spread above the bound,
   ineligible or failed runs, drift between the two reference points, points whose build differs from the rest. A flag is
   a line in the report with the row id and the evidence; whether a flag is a finding is a human step (the register).
3. **Annotations** (design section 6): the words of the stage pages that interpret the data are moved into
   `tools/bench/annotations/<section>.toml` keyed by row (`sweep/variant/value`), finding or section, with the number they were written against and a tolerance (default: the noise bound of the row's class); the report prints them beside the generated numbers; `check`
   fails (`ANNOTATION`) on a stale one (row gone from a sweep that ran, number moved past the tolerance, finding no longer open or without witness, section missing) so that prose cannot outlive its data; a note of a sweep that did not run is not shown and not checked; notes are shown only for the
   baseline build (`build.reference`).
4. **Output**: `<data dir>/report/` (a page per section id of the manifest, which correspond one to one to the pages of S1-S9, the tables as CSV and markdown, the plots as SVG with their
   source JSON, `report.md` that reads in order: state and label, ceilings, primary workload, the classes, loss and
   RTT, load, scalability, recovery, profiles and ranked bottlenecks, hypotheses, not-run list with commands, how to re-take
   each number) and a committed copy of the final one in `results/`. Deterministic: the same data directory gives
   the same bytes (`report --check`), so the committed copy can be verified against the data it came from.
5. **Every claim carries its command or its table**: the generated sections do by construction; the check fails on a
   generated number that has no source row.
6. **Tests** on the fixture suite: golden reports for a known data directory, a seeded stale annotation, a seeded
   missing profile, a seeded bimodal point, a seeded ineligible run, drift flagged, `--check` failing on an edited table.

## Files in scope

`tools/bench/suite.py`, `tools/bench/lib/suite_report*.py` (the readers the manifest marks `new`: ranking, drift, flags, hypotheses, crossovers), `tools/bench/noise.py` (`--sweeps`), `tools/bench/report.py` and `lib/` (extended, not
replaced), `tools/bench/annotations/`, `tests/bench/`, and the `compare` subcommand (design section 2: both sides a data directory's tables or a committed `results/` folder).

## Exit criteria

- `report` on the fixture directory equals the golden report; on a real data directory it produces a report whose sections
  correspond one to one to the stage pages S1-S9; the annotations carry every interpretive paragraph of those pages.

## Sweeps after the last edit

Full gate and the heavy suite.
