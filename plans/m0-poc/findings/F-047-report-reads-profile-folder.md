# F-047 — the report reads the profile tool's folder `runs/profiles/` as a sweep

**Kind:** bug (benchmark process). **Status:** found by P4-S9 (`tools/witnesses/F-047`), fixed, regression ([regressions.md](regressions.md)).

`tools/bench/report.py RUNS` takes every folder of the runs directory (but those starting with `_`) for a sweep. `tools/profile/profile.py run` writes its jobs to
`runs/profiles/<job>/` by default (P4-S8), so on a host that has taken profiles the command every stage page lists, `python3 tools/bench/report.py runs --out results
--orientation`, ends with status 1, prints one `DAMAGED profiles/<job>` line per job and writes `results/profiles.md`, `.csv`, `.runs.csv` and `.compare.csv` (82
"damaged runs", a page that reads "Class `unknown`") and two lines in `results/README.md`. The sweeps' own tables are unchanged (byte for byte the same files), so no number
was wrong; what broke is the documented command and the `--check` of the committed tables (it finds extra files) on exactly the host that took the profiles.

```
$ tools/witnesses/F-047/run.sh
report over the sweeps alone ends with status 0: yes
report with a profile folder beside them ends with status 0: no
a page for the profile folder is written: yes
```

Found while taking the one sweep P4 had not run (`pattern_oneway`) at the S9 and re-making the tables. Fixed: `tools/bench/report.py` leaves the folder `profiles` out (`NOT_SWEEPS`); the witness's expected output records the fixed behaviour. Worked around meanwhile by a scratch folder of symbolic links to the
sweeps' folders (every table of `results/` of S1 to S8 re-derives byte for byte that way).
