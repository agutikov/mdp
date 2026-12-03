# F-026 — the runner ends with a TypeError on a sweep point whose CPU budget is `unrestricted`

**Kind:** bug (benchmark process, not the library). **Status:** confirmed (`tools/witnesses/F-026`), found by P4-S1 (the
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

**Fix** (the commit that moves this row to the regressions): the runner resolves the word to the count of CPUs it may use before
anything reads the budget; `--dry-run` and the sweep header do the same; a test plans the point on a stand-in host.
