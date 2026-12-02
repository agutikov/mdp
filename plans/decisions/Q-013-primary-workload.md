# Q-013 — The primary workload is 4 KiB request/response

**Decision.** The owner's ruling (R-19): "Yes, 4 KiB request/response become
the primary workload". It follows from goal 1 of the protocol's goals
([../ideas/goals.md](../ideas/goals.md)): "independent parallell small
messages … Example application - random 4k network disk io".

What it means for every measurement from P2 on:

1. **The workload.** `mdp_peer --pattern reqresp --size 4KiB` with many requests
   open (`--outstanding`, swept 1 … 4096): every request is answered by the
   peer, the requester measures the round trip. A message of 4096 bytes carries
   the peer's 56-byte test header inside it. The same-size answer is the first
   form (supported today); the read form (small request, 4 KiB answer) and the
   write form (4 KiB request, small answer) need an answer-size option in
   `mdp_peer`, planned in P3-S3.
2. **Two network forms**, each its own result set:
   - MTU 9000, `block_size` 4 KiB: a 4 KiB message is one datagram (4116 bytes).
   - MTU 1500, `block_size` 1 KiB: a 4 KiB message is four blocks with bitmap
     confirmations.
   On loopback (MTU 65536) both are labelled loopback-only (Q-010 item 6).
3. **Headline metrics**: completed requests per second (IOPS), round trip
   p50 / p99 / p99.9, CPU per request at both ends, retransmitted share, socket
   drops (`UdpRcvbufErrors`).
4. **Conditions it is read under**, in this order: no loss; loss 0.1, 1 and 5 %;
   N:1 incast (N clients, one server); the same pair also carrying one large
   transfer (64 and 256 MiB) — the cost a large message puts on small ones;
   recovery after a burst of loss.
5. **Comparison**: framed TCP request/response with the same number of requests
   open, one connection per peer pair (O-009).
6. The one-way classes `iops` (64 B … 1 KiB) and `bulk` (1 MiB and up) stay as
   secondary result sets.

**Why.** The goals put many small independent messages first; block-device
I/O is the named example and the target applications (storage, databases)
work in requests and answers. A one-way rate hides the round trip, the tail and
the cost of loss, which this workload exposes.

**Applies to.** P2 (headline metrics), P3 (sweep class `reqresp`, first sweep
files, the answer-size option), P4 (the first rows of S3-S7), P5 (an
optimization is judged first on this workload, R-5), P6 (report headline), and
the exit criteria of later milestones ([../protocol-goals.md](../protocol-goals.md)).
