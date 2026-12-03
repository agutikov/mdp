# F-023 — `stop_sequence` failed once in the TSan build of the gate (not reproduced)

**Kind:** flaky test, cause unknown (the library and the test are untouched by the commit under test). **Status:** open, found by
the gate of the F-021 fix (one failure in one gate run; found while nothing else ran on the host).

`meson test -C build/tsan stop_sequence` (`tests/test_stop.cc`) failed with exit status 1 in the TSan step of `./run_tests.sh`
(4.5 s, in the middle of the suite: the other 45 tests of the step passed). The log kept by `--print-errorlogs` lists only the
last 100 lines, all `info` lines of the library (a stop sequence of two instances), so the failing `CHECK` is not known. Afterwards the
same test passed 6 of 6 runs alone and 25 of 25 runs (`--repeat 25`) with `properties`, `lossy` and `large` running beside it in
the same build.

Next step when it shows again: run the failing test with the full output (`meson test -C build/tsan stop_sequence -v`), file the
`CHECK` line here and decide whether it is the test (a wait on the stop sequence under a slow build, as F-016) or the library.
