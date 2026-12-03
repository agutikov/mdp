# F-024 — `reliable` (`stop_drains`) fails under ASan when the host is busy: it ordered two threads with a 1 ms sleep

**Kind:** test sensitivity (not a wrong answer of the library). **Status:** found by the gate of the F-021 fix (4 failures in 8 runs
of `meson test -C build/asan reliable` right after a gate), fixed, regression ([regressions.md](regressions.md)).

`tests/test_reliable.cc`, `stop_drains`: `stop(20s)` runs on a thread, the test sleeps 1 ms and expects the next `send()` to be
refused (`stopped`). In an ASan build on a busy host the thread had not reached `stop()` after 1 ms: the send was accepted
(`CHECK failed: r.status == mdp::send_status::stopped`) and the delivered count was 201 instead of 200. The library did what
it should; the test read the speed of the build (F-016 again).

**Fix.** The test sends until one message is refused (the ones accepted before that are drained and delivered, and are counted), a
wait by outcome, not by time; 10 of 10 runs under ASan afterwards.
