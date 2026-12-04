# F-050 — links of the suite's `report.md` point outside the report

**Kind:** bug (benchmark process). **Status:** found by P4-S13 (`tools/witnesses/F-050`), fixed, regression ([regressions.md](regressions.md)).

`report.md` of a suite data directory is the pages of `sections/` one after the other. The links those pages hold are written for `sections/<id>.md` (`../derived/<id>.md`,
`../tables/<sweep>.md`); copied into `report.md`, one level up, they point at `derived/` and `tables/` beside the `report/` folder, where nothing is. Twenty-four links of a
smoke report; every one is a link `tools/check_links.py` reports once the report is kept under `results/` (the gate checks every relative link of `results/`). No number is
wrong; the generated page's references do not open, and the first commit of a suite run to `results/` turns the gate red for a second reason besides [F-049](F-049-suite-run-in-results.md).
The test over the fixture directory held the golden files, which `check_links.py` does not read.

```
$ tools/witnesses/F-050/run.sh
report written: yes
every link of report/sections resolves: yes
every link of report/report.md resolves: no
```

Found while keeping a smoke report under `results/suite/` to try the owner's procedure for the full run.

Fixed: `report.md` drops the `../` of the links it takes from the section pages; the golden report is regenerated; the witness's expected output records the fixed behaviour.
