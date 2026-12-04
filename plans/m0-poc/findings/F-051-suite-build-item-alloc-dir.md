# F-051 — the suite's `build` item fails on a host without `build/alloc`

**Kind:** bug (benchmark process). **Status:** found by the owner's first `./run_benchmarks.sh all --profile smoke` on the real host (`tools/witnesses/F-051`), fixed, regression ([regressions.md](regressions.md)).

The third command of the item `build` is `ninja -C build/alloc`: it builds the counting `operator new` build but never configures it. The other two commands (`tools/bench_build.sh`)
run `meson setup` when their directory is missing. On a host where `build/alloc` was never made (`build/` is git-ignored and holds only `bench-release` and `bench-release-g`)
the command stops with `ninja: fatal: chdir to 'build/alloc' - No such file or directory`, the item fails after its two attempts, and `check` fails for the whole run
(`failed: exit 1 after 2 attempts`; the other items ran). The earlier smoke runs passed on a tree where `build/alloc` had been configured by hand; the guide's gate test runs the
suite over fixtures, which replace the item's commands, so no gate step ever ran the real commands in a tree without that directory.

```
$ tools/witnesses/F-051/run.sh
ninja -C build/alloc in a tree without that directory: exit 1
```

Log of the failed item: `runs/suite-unoptimized-d7e9f7703f97-smoke-1/items/build/log.txt`. Without the build the profile jobs' allocation pass reports `unavailable` (`tools/profile/profile.py`).

Fixed: the third command is `tools/alloc_build.sh` (configures `build/alloc` with `-Dcount_allocs=true` when it is missing, builds only the counting library, prints its path). The gate's `test_build_item` runs the item's real commands' shape and the script in a scratch directory; the witness's expected output records the fixed behaviour.
