# F-016 — `test_restart` fails under ASan/UBSan on this host

**Kind:** test sensitivity (not a wrong answer of the library). **Status:** open, found in P2-S2.

`tests/test_restart.cc` waits at most 20 s (`wait_for`, wall clock) for 12000 messages of a restarted
sender to be received and confirmed. In the `build/asan` configuration the test fails on this host
(`CHECK failed` at the two waits of the case with `count_b` = 12000, then the counts of
`delivered_b` and `b_confirmed`), alone or inside the gate, at the baseline commit `6249403` as well as after P2-S2:
the gate's ASan step is red here for a reason that is not a change of the library. It fails the same way in the TSan build (`build/tsan`) and passes in the release build. Not reproduced elsewhere; the cause is not established (the deadline against the speed of
the sanitizer build is the suspect, not a lost message: nothing is claimed).

Next step: run `meson test -C build/asan restart` with the 20 s limit raised, to tell a slow run from a lost
message (a lost message would show `messages_timed_out` or a missing id), then decide whether the limit or the
case size changes. Verdicts of the gate never read a clock, so a fixed wall-clock wait is itself the thing to remove.
