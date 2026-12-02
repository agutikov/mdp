# F-016 — `test_restart` fails under ASan/UBSan and TSan on this host

**Kind:** test sensitivity (not a wrong answer of the library). **Status:** fixed in P2-S2, regression
([regressions.md](regressions.md)).

`tests/test_restart.cc` waited at most 20 s (`wait_for`, wall clock) for 12000 messages of a restarted
sender to be received and confirmed, with a retransmission timeout of 20 ms. In the `build/asan` and `build/tsan`
configurations the test failed on this host (the two waits of the case with `count_b` = 12000, then the counts
of `delivered_b` and `b_confirmed`), at the baseline commit `6249403` as well as after P2-S2; it passed in the
release build.

**Cause (taken with the limit raised to 300 s and the counts printed every second, ASan build):** the run was
slow, no message was lost. The receiver had all 12000 messages after 6.6 s; but in the meantime the sender had
sent 77000 retransmissions (a 20 ms timeout is short against the speed of the sanitizer build, and the
retransmissions slow the run further) and had given up 164 messages after `retransmission_retry_limit`
(`messages_timed_out` 164): a message given up never becomes `delivered_by_peer`, so the wait for the
confirmation of all 12000 could not end, however long. The outcome of a given-up message is unknown by
definition (`docs/api.md`); here the receiver had them.

**Fix:** the sender runs of the test use a 2 s retransmission timeout (nothing is lost on loopback; the
pattern of `test_reliable`: `messages_wait_for_the_peer`), and the waits for large counts allow time for
progress, not for the whole (`wait_for_count`: the time starts again whenever the count grows, a stuck run
still ends it). Other tests with a fixed wall-clock wait use the default timeout or a retry limit of 80, or
counts of 200 to 4000; none of them gave up messages.
