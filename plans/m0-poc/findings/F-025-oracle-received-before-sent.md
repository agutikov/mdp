# F-025 — the oracle of the lossy tests reports "received a message that was never sent" when the receiver is faster than the sender's bookkeeping

**Kind:** test sensitivity (not a wrong answer of the library). **Status:** found by the gate of the P3 close, in the plain test step (`meson
test -C build large` failed once), fixed, regression ([regressions.md](regressions.md)).

```
case 'size 65536 loss 0% block 1024': oracle: received a message that was never sent: peer 0 id 7
../tests/lossy_harness.h:264: CHECK failed: false
```

`tests/lossy_harness.h`: the sending thread calls `a.send()`, and only when it returns the id is known, then `orc.sent(0, r.id, ...)`. The
comment above the call says "the oracle must know the id of a message before it can arrive"; it cannot, the id is the answer of `send()`.
A message of 64 blocks at no loss can be received and taken by the consuming thread between the return of `send()` and the call of
`orc.sent()` when the sending thread is not running (the gate runs the tests in parallel on a busy host), and `reliable_channel::received`
(`tests/oracle/oracle.h`) judges at once: an unknown key is a problem. The library delivered a message it had accepted; the oracle saw the
two events in the other order.

**Fix.** The oracle holds a received message it does not know yet (key, hash, size) and judges it when `sent()` comes (the payload against
the hash) or at `verify()` (never sent); `tests/test_oracle.cc` holds the two orders, a payload that differs in either, a message received
twice and one that is never sent.
