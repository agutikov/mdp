# F-028 — the harness validation calls a host "results" that the runner calls "orientation only", and counts the runs of earlier takes

**Kind:** bug (benchmark process). **Status:** found by P4-S1 (`tools/witnesses/F-028`), fixed, regression ([regressions.md](regressions.md)); found (`validate.py all` on the host
after the owner switched the platform profile to `performance`, the governor still `powersave`).

Two readings of one state. `tools/bench/validate/vlib.py` `power()` reads the mains adapter and the platform profile; the runner
(`hostenv.power_state`) reads those and the governor of the run's CPUs, so on this host (AC on, profile `performance`, governor
`powersave` with the `performance` energy preference) the validation printed "results (AC online, platform profile performance)" over
numbers whose every run the runner had labelled `orientation_only`. Two tools reporting one quantity must not disagree.

```
$ tools/witnesses/F-028/run.sh
validate.py says orientation only: no; the runner says: yes; they agree: no
```

Second defect, found at the same take: a check takes its runs from `runs/validate/<check>/`; a take into a folder that holds an
earlier take's runs (the tree has moved since, so the run ids differ) counts them too: `FAIL: W=0 ns: 6 runs (2 points x 3 repeats)
counted, 12 did` and `the observer saw every process (36 not seen)`; the checks passed in a fresh folder.

**Fix.** `vlib.power()` is the runner's `hostenv.power_state`; each check starts from an empty folder of its own
(`validate.fresh_take`); `tests/bench/test_validate.py` (`test_power_label`) holds that the two agree on a fake `/sys` and that a take
starts clean. The by-name checks were taken after the fix.
