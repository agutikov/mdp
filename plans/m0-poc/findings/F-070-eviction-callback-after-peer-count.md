# F-070 — The test `reliable` reads the count of `on_peer_evicted` calls before the callback has run

**Kind:** flaky test. **Status:** confirmed (`tools/witnesses/F-070`), found by the gate of P4a-S4, open: older than the refactor, not fixed.

**Reproduction** (after `ninja -C build`):

```
$ tools/witnesses/F-070/run.sh
on_peer_evicted calls when peer_count() is 0: 0; later: 1
```

The library built from the commit the refactor started on (`dde36e5`) prints the same line.

**What the gate showed.** `reliable` of the TSan build: `tests/test_reliable.cc:271: CHECK failed: (evicted.load()) == (1)`, with the
line `idle for 300ms: evicted` of the sender thread printed after the failed check. Thirty runs of that test alone in the same build
all passed.

**Cause.** `sender_evict_idle_peers()` (`src/mdp/sender.cc`) removes the peer from the table, counts it, logs the line and then calls
`on_peer_evicted`. `idle_peers_are_evicted()` waits for `peer_count() == 0` and checks the number of calls at once. The public
headers promise the call without library locks held, not before `peer_count()` has changed: the test asks for an order the library
does not give.

**Effect.** A gate run can fail on `reliable`. Nothing the library delivers or reports is wrong by this.

**What a fix is.** The test waits for the call as it waits for the count of peers. Until then a gate run that fails on this line is
run again and named, as with F-023 and F-035.
