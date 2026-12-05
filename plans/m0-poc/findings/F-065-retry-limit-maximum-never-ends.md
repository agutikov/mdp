# F-065 — `retransmission_retry_limit=4294967295` is accepted and the first peer record is never made: `connect()` does not return

**Kind:** bug (library, hang on an accepted configuration value). **Status:** confirmed (`tools/witnesses/F-065`), filed by P4a-S3, fixed in P4a-S4, regression
([regressions.md](regressions.md)); the expected output of the witness records the fixed behaviour.

**Reproduction** (after `ninja -C build`):

```
$ tools/witnesses/F-065/run.sh
retransmission_retry_limit=1000000: accepted; connect() returned
retransmission_retry_limit=4294967295: accepted; connect() did not return within 20 s
```

**Cause.** `hold_limit_of()` (`src/mdp/peer.cc:37`) sums the waits with `for (uint32_t k = 0; k <= c.retransmission_retry_limit;
k++)`: for the largest value the condition is always true. The key's parser accepts every 32-bit value (`src/mdp/config.cc:205`).
The loop runs in the constructor of a peer, under the peer table's mutex (`peer_table::get_or_create_peer`), so every thread that
looks a peer up waits behind it. Large values below the maximum end, after as many steps as they say.

**What a fix has to keep.** The sum for every other value (it saturates in time long before it matters); no value the key accepts
makes the cost of a peer record grow without bound.

**Fix (P4a-S4).** `hold_limit_of()` computes the sum: the doubling waits as a power of two, the rest as one product, in 64 bits, saturating at half of what
`steady_clock::duration` takes. For every limit whose sum the loop could form, the value is the same (the test compares them).
