# F-044 — after a loss event the loop moves again only at the next resend of the doubling timer: an outage of 5 s leaves 1.2 s of idle after the path is back, a burst that takes all open requests 3 s (W-2 measured)

**Kind:** limitation (protocol-goals W-2, measured). **Status:** confirmed (`tools/witnesses/F-044`), open: found by P4-S7 (`reqresp_outage`, `reqresp_recovery_burst`, 5 of 5 runs of each point).

With a fixed `packet_retransmission_timeout` of 200 ms and a wait that doubles, a message is sent again at 200, 600, 1400, 3000, 6200 ms after its first transmission, and nothing else tells the sender the path is back. Measured (orientation only, profile `balanced`; 4 KiB request/response, 64 open, the library's own filter):
**outage** (everything the requester sends dropped from its first datagram) 0.5, 2 and 5 s: the first request that completes after it does at 606, 3008 and 6207 ms (the timer: 600, 3000, 6200), so the loop is idle for 0.1, 1.0 and 1.2 s after the path was back;
**burst** of N consecutive datagrams: 1 to 16 cost the one request 202 ms and no stall; 64 (the 64 open requests) 204 ms with the loop quiet for 200 ms; 256 (four rounds of the 64) 3005 ms with the loop quiet for 2.8 to 2.9 s. The recovery time is the timer's, to 1 % (range of 5 runs 0.5 %), not a distribution.

```
$ tools/witnesses/F-044/run.sh
outage of 2 s: first response after the outage between 2.9 s and 3.2 s: yes; no response in the second after the path was back: yes
```

**Consequence.** The cost of a lost datagram is one timeout whatever the loss pattern, and the cost of a longer outage is the next timer step, up to the doubled wait (the wait that ends at 6.2 s after the 5 s outage is the fifth, 3.2 s long, and 1.2 s of it came after the path was back). Nothing here is a wrong answer.
