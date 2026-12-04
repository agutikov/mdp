# F-049 — a suite run kept in `results/` fails the inventory check of the gate

**Kind:** bug (benchmark process). **Status:** found by P4-S13 (`tools/witnesses/F-049`), fixed, regression ([regressions.md](regressions.md)).

`tools/bench/suite_inventory.py --check` (a generator of the gate) walks every file of `results/` outside `results/profiles/` and wants a producer for it: the table of a
sweep or an `[[artifact]]` of the manifest. A suite run is kept in `results/` as a folder of its own (the report of a data directory, its `suite.json` and `preflight.txt`: the
owner's step after a full run, [suite-proof.md](../p4-baseline/suite-proof.md)); every file of it, some 65 for a smoke run and more for a full one, is reported as "no producer", so the
first commit of a suite run to `results/` turns the gate red. No number is wrong; the check read a folder of runs as the manual baseline's report.

```
$ tools/witnesses/F-049/run.sh
the inventory finds nothing to say about results/ alone: yes
with a suite run kept under results/suite the inventory finds nothing to say about it: no
```

Found while writing the owner's procedure for the full run (the stage's one run is the owner's): the procedure commits the run into `results/suite/<data directory name>/`.

Fixed: `tools/bench/suite_inventory.py` leaves the folder `results/suite/` out of the files of the report and instead requires of each `results/suite/<name>/` a `suite.json` and a `report/report.md` (the two
files `compare` reads); the witness's expected output records the fixed behaviour.
