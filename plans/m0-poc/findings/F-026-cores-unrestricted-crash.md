# F-026 — the runner ends with a TypeError on a sweep point whose CPU budget is `unrestricted`

**Kind:** bug (benchmark process, not the library). **Status:** found by P4-S1 (`tools/witnesses/F-026`), fixed, regression ([regressions.md](regressions.md)) (the
sweeps `cores_iops` and `reqresp_cores`, whose last value is the ideas' "unrestricted").

The sweep parser accepts `cores = "unrestricted"` (`tools/bench/sweep.py`, the last value of the CPU-core row of the matrix) and the plan
carries it as the point's `cpu_budget`; the runner reads the budget as a count (`hostenv.choose_cpus(n)` slices the list of
cores by it), so the first run of that point ends the whole invocation with `TypeError: slice indices must be integers`
and a traceback: the sweep's remaining points are not run, no run record says why, and `--dry-run` fails the same way. The tests
of the runner and of the sweeps never plan this value on a real host.

```
$ tools/witnesses/F-026/run.sh
dry run of cores=unrestricted: failed (TypeError)
```

**Reading of the word.** The matrix says only "unrestricted". Taken (ledger): every CPU the runner may use, pinned as any other
budget (the performance cores first, one hardware thread per core, then the siblings, then the efficiency cores), recorded as the
integer count of them (`docs/run-record.md`: `cpu_budget` is an integer).

**Fix.** `Runner.runs()` resolves the word to the count of CPUs the runner may use before anything reads the budget (the dry run,
the sweep header and the record see an integer); `tests/bench/test_runner.py` (`test_unrestricted`) plans and runs the point on the
stand-in peer and holds the count in the record and the pinning to every CPU. The sweeps `cores_iops` and `reqresp_cores` were
run again from the start after the fix (the invocation that met the word had stopped after its first repeat).
