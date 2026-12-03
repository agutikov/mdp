# F-018 — `decided_counters_consistent` fails now and then in the ASan build (`three_to_one`)

**Kind:** test sensitivity (not a wrong answer of the library). **Status:** fixed in P2-S7 (found by the gate of the
closing commit), regression ([regressions.md](regressions.md)).

`tests/metrics/metric_checks.py`, check `decided_counters_consistent`: the datagrams a peer handed to the kernel
(`tx_packets`) may fall short of those it decided to send (`tx_decided_packets`, before the packet filter) by at most 2,
"a batch that `stop()` interrupts between the decision and the kernel call". The library does leave such a batch
unsent: `sender_send_messages` returns when `inst.stopping()` becomes true between two `sendmmsg()` calls
(`src/mdp/sender.cc`), and the datagrams of the batch were counted as decided when it was built. An idle batch holds
the service datagrams of **every peer** (a heartbeat and a confirmation each, and from the stop sequence a closing
notice), not of one, so the bound of 2 is right for a pair and wrong for the scenario `three_to_one` (one receiver,
three senders), whose receiver has three peers.

**Evidence.** `meson test -C build/asan metrics_runs` (ASan/UBSan build, the gate's second test step) failed in the gate of the
closing commit, and in 2 of 14 further runs of the same command (`for i in $(seq 8); do meson test -C build/asan metrics_runs -v | grep ^FAILED; done`):

```
FAILED: three_to_one: decided_counters_consistent: receiver: 343 datagrams sent, 349 decided, 0 dropped and 0 duplicated by the filter
FAILED: three_to_one: decided_counters_consistent: receiver: 371 datagrams sent, 374 decided, 0 dropped and 0 duplicated by the filter
```

The release build's run of the same scenario passes in the gate (a faster build rarely has the stop land inside a batch).
Present since the stop sequence (P2-S5c) gave the sender more service datagrams to send at the end and since the scenario
exists; the earlier gates passed by chance. Nothing is lost: the counters of the library are right (a decided datagram that
the stop did not let go out is, by definition, not sent).

**Fix.** The bound follows the number of peers of the instance: `3 * peers` (heartbeat, confirmation, closing notice).
The self-test `metrics_selftest` still breaks the check (a decided datagram not counted, `drop_4k`), and ten runs of
`meson test -C build/asan metrics_runs` after the change all passed.
