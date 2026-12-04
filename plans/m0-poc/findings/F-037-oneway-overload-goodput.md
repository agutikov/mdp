# F-037 — under one-way overload the library's goodput falls to 0.6 of its closed-loop rate: the generator spins on a full send queue and a sixth of the data datagrams are sent again

**Kind:** limitation / performance (the library with the peer's generator, as left by P1; nothing is changed, R-9). **Status:** confirmed
(`tools/witnesses/F-037`), open: found by P4-S5 (`offered_load_iops`); the cause is not established (P4-S8).

One-way 1 KiB messages (`tools/bench/sweeps/offered_load_iops.toml`, 4 CPUs, loopback). Up to 100 % of the calibrated closed-loop rate the library delivers what is offered
(`python3 tools/bench/overload.py runs offered_load_iops`: 238 700 messages/s at 100 %). At 150 % (overload) it delivers 143 000: 0.60 of the closed-loop rate, 0.40 of the offered; the framed TCP
and the raw UDP baselines deliver 0.99 and 1.0 of their closed-loop rate at the same point (they cannot do more: the same loop, 0.66 of 150 %). In the sender's records (median of 5): 49.9 million retries of a full
send queue (`send_queue_full_retries`; none at 100 %) and 34 000 messages pending at the peak of the queue (the bound is 65 536 packets, `max_enqueued_packets`); in repeat 1 the generator thread `peer-gen` takes 20.8 CPU s of the
process's 31.9 over the 12 s on 4 CPUs (8.0 of 14.3 at 100 %) and 713 000 of the 4 248 000 data datagrams are sent again (`retransmissions_data`; none at 100 %, 17 %). Memory is bounded (every verdict holds, 131 MiB resident at the sender, 189 at the responder); the drain after the load ends takes 1.3 s against 0.5 s.

```
$ tools/witnesses/F-037/run.sh
goodput at overload under three quarters of the goodput at 100 %: yes
retries of a full send queue over ten million at overload: yes
over a tenth of the data datagrams sent again at overload: yes (at 100 %: no)
```

**What is not known.** Whether the loss is the generator's busy retry taking CPU from the library's own threads (the generator is the peer's, `src/peer/`; the application of a real
user waits on a full queue differently), or the library's: the retransmissions of messages whose confirmations were late (starved threads) are the likely second half. Nothing here tells which; the profile of the point
(P4-S8) does. The request/response workload does not meet this: the open requests are capped (64), the queue never fills and the goodput at overload is 0.94 of the closed-loop rate.

**P4-S8.** It is not the generator taking CPU from the library: on 8 CPUs the goodput is the same (`oneway_overload.cpus8`: 115 thousand messages/s against 129 on 4; 100 %: 268 thousand, nothing resent), and the library's threads are at most 0.29 busy. The generator spends 12 % of its samples in `sched_yield` and 25 % in the queue's mutex; 18 % of the bytes are resent. Whether the retries contend with the library's send thread
for the peer's mutex is not tested (`perf lock`, root). [bottlenecks.md](../p4-baseline/bottlenecks.md) B-7.
