# F-043 — one request held back for longer than about 6 s stops the whole loop: the sender starts no message more than 65 536 ids after the oldest unconfirmed one (W-1 measured)

**Kind:** limitation (protocol-goals W-1, measured). **Status:** confirmed (`tools/witnesses/F-043`), open: found by P4-S7 (`reqresp_hold_message`, 5 of 5 runs at 10 s).

`reqresp_hold_message` (4 KiB request/response, 16 open, loopback through `tools/udp_shim.py`, which drops every transmission of one chosen request for the time asked; orientation only, profile `balanced`): the held request completes with the first
resend of the retransmission timer (200 ms, doubling: 200, 600, 1400, 3000, 6200, 12600 ms) at or after the time it was held, and the others keep flowing at 86 to 90 % of their rate before the hold (15 of 16 slots: 94 %) **until 65 536 message ids have been started after the held one**
(`max_enqueued_packets`: `src/mdp/peer.cc`, the id span from the oldest unconfirmed message) -- then nothing is sent until the held request completes. At 10 s held: the loop is quiet for 5.7 s (samples of 100 ms: 5.6 to 5.8 s over 5 runs; the span of 65 536 ids at the 9 to 10 thousand
requests per second of the hold is 6.8 s, and the request completes at 12.6 s), the held request's round trip is 12.6 s, and the rate over the run is 0.77 of the reference through the same shim. At 1 s and 5 s held there is no stall (the resend at 1.4 s and 6.2 s come first).
Delivery is unaffected: every request is answered once, no verdict failed (sent equal received in all 20 runs).

```
$ tools/witnesses/F-043/run.sh
held for 10 s: the held request completed after more than 12 s: yes; the loop was quiet for more than 4 s: yes
```

**What it is not.** Not a loss of data; the cost of a message that is stuck is the others' stop after the span, which at a higher rate comes sooner (at 0.33 million messages/s one timeout). The 64-open row of the same sweep, tried before the table was taken, overloaded the Python shim (a retransmission storm of the responder's responses); the table is at 16 open, where the reference through the shim is clean (no retransmission).
