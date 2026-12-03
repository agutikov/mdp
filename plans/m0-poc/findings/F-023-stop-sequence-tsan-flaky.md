# F-023 — `stop()` returns false after a clean network part: `quiescent()` is asked twice (`stop_sequence` fails in about one run in thirty under TSan)

**Kind:** bug (library, small: the answer of `stop()`; the sequence itself is not shown to lose anything). **Status:** confirmed
(`tools/witnesses/F-023`), open: filed in P3-S7, not fixed there (a library change; the design question is below). First seen as a
single failure of `meson test -C build/tsan stop_sequence` in the gate of the F-021 fix, whose log kept no `CHECK` line.

**Reproduction** (this host, `balanced` profile, AC on, other work on the host; TSan build, `build/tsan`):

```
$ meson test -C build/tsan --no-rebuild stop_sequence --repeat 40          # one at a time: 3 failures in 40
$ for i in $(seq 60); do build/tsan/tests/test_stop; done                  # one at a time: 1 failure in 60
$ the same with three copies at once and the rest of the TSan suite running: 3 failures in 105
```

Seven runs failed of the 205. In six the failing check of `tests/test_stop.cc` is the answer of a `stop(...)` that returned false:

```
tests/test_stop.cc:190: CHECK failed: stop_result            (scripted_sequence, 2 runs)
tests/test_stop.cc:305: CHECK failed: result                 (linger_for_the_last_confirmation, 2 runs)
tests/test_stop.cc:624: CHECK failed: r.stop_returned_true   (invariance, 2 runs)
```

The seventh, one of the three of the first 40, is another check of `invariance` and may or may not have the same cause: `seed 1 stop after 40
block 4096: A saw 13 answers confirmed, B's application got 25` (`tests/test_stop.cc:610`). It was seen once and is not explained here.

**Cause** (shown on a scratch copy of the tree with a print in `context::stop`, the repository untouched): `context::stop()`
(`src/mdp/context.cc`) leaves its network loop because `in.quiescent()` was true (`by_budget=0 stopping=0`), and then asks
`in.quiescent()` again for `network_clean`. `quiescent()` is not monotone: while the instance is closing it needs the peer's watermark to
have passed every confirmed id, and a datagram that arrives in between (in the linger case, the peer's resent message at its
20 ms retransmission timeout, which is when the loop ends) puts an entry back. The second answer was false and `stop()` returned false:

```
DBG stop: loop ended by_budget=0 stopping=0 quiescent_now=0
DBG stop: dropped=0 network_clean=0
tests/test_stop.cc:305: CHECK failed: result
```

The linger case alone in a loop (`tools/witnesses/F-023/run.sh`: the committed case, 6 processes of up to 100 runs): 15 of 30 processes
failed before 100 runs. With `network_clean` taken from the loop's own last answer (a four-line change, scratch copy only), 0 of 30 failed
in the same loop. (120 runs of the whole test with only the print added failed 0 times: the rate of the whole test is a few per cent, and
the print moves the timing; the isolated case is what shows the cause.)

```
$ tools/witnesses/F-023/run.sh
first failing check: tests/test_stop.cc:305: CHECK failed: result
FAIL: stop() returned false in at least one of 6 x 100 runs of the linger case
```
(the line `FAIL` or `no failure` depends on the host: the race is rare on a quiet one.)

**Not fixed here, and why.** Taking the loop's own answer makes `stop()` return true, but the datagram that arrived after the loop's
last look is the case the linger exists for: the peer resent a message because it did not see the confirmation, and the instance
closes its socket without confirming it again; the application still gets the message, the sender may end it as `timeout`. Whether the
loop must look again after a settling period, or the late datagram is answered before the close, is a protocol-behaviour choice (the stop
sequence of the library, [stop-sequence-design.md](../open_questions/stop-sequence-design.md)); the library is the owner's to change
(O-098). Until then the TSan and ASan steps of the gate can fail on `stop_sequence` once in about thirty runs; a failure with one of the
three checks above is this finding, not a new one.
