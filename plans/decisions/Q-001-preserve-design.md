# Q-001 — The PoC preserves protocol design, threading model and I/O backend

**Decision.** Through M0 the protocol concept (message ids with flags, batched
confirmations, watermark trimming), the two-thread model (one receiver thread,
one sender thread) and the `recvmmsg`/`sendmmsg` backend stay. Wire-format
changes are allowed only where a stage brief names them as required to finish
unfinished functionality (retransmission, fragmentation, bitmap confirmations),
and each is listed in that stage's report.

**Why.** R-1, R-6, R-7 in [../rulings.md](../rulings.md).

**Applies to.** All of M0. Reopen only on new findings and with the owner.
