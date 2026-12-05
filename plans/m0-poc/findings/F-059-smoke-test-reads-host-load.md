# F-059 — the `--redo` check of `test_smoke` fails when the host is busy

**Kind:** flaky test (the test depends on the host's load). **Status:** reported once by the owner's earlier run (not found in 30 repetitions of `test_smoke` on an idle host, ~10 s each); reproduced with one busy loop per CPU (8 of 8 repetitions failed); fixed, regression ([regressions.md](regressions.md)).

`test_smoke` runs the real runner with the stand-in peer and the real `/proc`: before each run the runner reads `/proc/stat` for the busy share of the run's CPUs and flags `noisy_neighbour` above its limit. On a busy host
(the gate's other steps, the owner's own work) the run of `msgsize_iops` taken after `--redo` is flagged, the suite sets it aside and takes it again, up to the limit of retakes, and `aside/msgsize_iops` holds five folders, not the one the check expects:
`FAILED: --redo moves the item's run to aside/ and takes it again`. Nothing is wrong with the suite; the test reads a quantity of the host.

```
$ tools/witnesses/F-059/run.sh
result: the check of --redo failed on a busy host
```

Fixed: the runs the test takes with the real runner are given `--noise-limit=1.0` (the flag itself is held by the stand-in runner's tests); 30 of 30 repetitions pass on an idle host and 4 of 4 with one busy loop per CPU, the witness says `passed`.
