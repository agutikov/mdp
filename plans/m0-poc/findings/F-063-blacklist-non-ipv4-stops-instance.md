# F-063 — `blacklist()` takes an address that is not IPv4; unblocked, such a peer stops the whole instance with `send_failed`

**Kind:** bug (library). **Status:** confirmed (`tools/witnesses/F-063`), filed by P4a-S3, fixed in P4a-S4, regression
([regressions.md](regressions.md)); the expected output of the witness records the fixed behaviour.

**Reproduction** (after `ninja -C build`):

```
$ tools/witnesses/F-063/run.sh
blacklist([::1]:9, true): accepted, peers 1
  within 3 s: failed() false
blacklist([::1]:9, false): accepted, peers 1
  within 3 s: failed() true (sendmmsg() failed: Address family not supported by protocol)
```

**Cause.** `context::blacklist()` (`src/mdp/messaging.cc:192`) makes a peer record for whatever address it is given; `connect()`
refuses anything but IPv4 (`messaging.cc:136`). A record that is not blacklisted is sent to on the IPv4 socket, `sendmmsg()` fails
with an errno that is taken as unrecoverable, and both threads stop: one call with a wrong address ends the traffic with every
peer. An address that was blocked first and unblocked later does the same.

**What a fix has to keep.** IPv4 addresses behave as now; a non-IPv4 one is refused the way `connect()` refuses it, or makes no
record.

**Fix (P4a-S4).** `blacklist()` refuses an address that is not IPv4 the way `connect()` does, before a record exists (choice shown in the owner ledger, O-136).
