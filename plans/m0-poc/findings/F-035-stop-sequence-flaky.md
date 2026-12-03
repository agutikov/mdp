# F-035 — the test `stop_sequence` fails intermittently under ASan/UBSan (`CHECK failed: stop_result`)

**Kind:** flaky test, cause not established (library or test; nothing is changed, R-9). **Status:** confirmed (`tools/witnesses/F-035`), open:
found by P4-S4 (the stage's gate run).

`tests/test_stop.cc:190`, the case in which the peer's watermark passes everything and the stopping side's `a.stop(30s, 30s)` is expected to
return true, returned false. Seen in the sanitizer run of the stage's gate (`tests under sanitizer address,undefined`: 47 of 48 tests passed, this one failed in
3.7 s), then once in 42 runs of `meson test -C build/asan stop_sequence --repeat 60` and once in 53 runs of the test binary in a loop; the other
runs pass. The sources of the library and the test are those of the previous commits (the stage changes only `tools/`, `tests/bench/` and `plans/`), and the
host carried nothing else but the gate. The non-sanitizer build is not looped here.

```
$ tools/witnesses/F-035/run.sh
CHECK failed: stop_result
```

**What is not known.** Whether `stop` can return false when the peer's confirmations and watermark arrive in an order the test does not expect (a library
race at the end of the stop sequence), or the test's own timing (the three `wait_for`s and the 20 ms `receive` before `stopper.join()`); whether it happens without
the sanitizer. A gate run that fails on it is run again; a second failure is looked at.
