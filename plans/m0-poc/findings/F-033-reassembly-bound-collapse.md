# F-033 — with the reassembly bound a few messages deep, one-way 1 MiB messages in 4 KiB blocks collapse to a tenth of the rate

**Kind:** performance / limitation (the library as left by P1; nothing is changed, R-9). **Status:** confirmed
(`tools/witnesses/F-033`), open: found by P4-S3 (first form of `blocksize_bulk`).

`max_reassembly_bytes` 0 is four times `max_message_size`. With `max_message_size` 4 MiB (the first form of `blocksize_bulk`,
since replaced by 7 MiB) the bound is 16 MiB, 16 messages of 1 MiB. With 4 KiB blocks the receiver's reassembly memory reached it
(peak 15 729 120 bytes of 16 777 216) in all five repeats of the sweep, with the host carrying a load of 3 (a web browser beside
the run): the receiver dropped 7.1 to 8.0 million blocks of new messages unconfirmed in the first three repeats (`blocks_dropped_limit`),
the sender sent 54 to 79 % of its bytes again (`retransmitted_bytes_share`), the goodput was 46 to 787 messages a second (median 98.6, 4 repeats
counted; one failed `bounded_memory`, one did not end in the runner's time) against 1711 to 1726 for the same point with 7 MiB
(bound 28 MiB; `results/blocksize_bulk.md`) and 1728 for 8 KiB blocks. On a quiet host (load 1) with the same 4 MiB the collapse
came in one repeat of three and in none of five: the working set (14.7 MiB peak) is at the bound and a short stall of the receiver
tips it over. With `max_message_size` 2 MiB (bound 8 MiB) it is not intermittent, the witness: goodput 10 to 18 messages a second
against 1740 for 8 KiB blocks. Once the bound is hit the loss is not self-correcting: the dropped blocks come back on the sender's
retransmission timer (200 ms, doubling), when more blocks of new messages arrive.

```
$ tools/witnesses/F-033/run.sh
4 KiB blocks: sent more than half of the bytes again: yes
8 KiB blocks: sent more than half of the bytes again: no
goodput of the 4 KiB point below a tenth of the 8 KiB point: yes
```

**What is not known.** Why 8 KiB blocks do not reach the bound (peak 5 to 9 MiB at 1 MiB messages: fewer, larger blocks in flight
per message window) and whether the retransmission storm is one mechanism (bound reached, blocks dropped, timers) or two; P4-S8.
Related to W-14 (memory bounds for large messages) and W-7 (no flow control); not a requirement here.

**P4-S8.** One mechanism: with the bound full of incomplete messages and the sender's window full of unconfirmed ones, the sender resends their blocks on the doubling timer and 87 % of the datagrams the receiver gets are dropped at the bound (`reassembly_bound_1mib`: 103 messages/s against 1.25 thousand with the 7 MiB bound,
87 % of the sender's bytes resent, its `mdp-recv` idle, the generator waiting on the full window). The point is bistable (the 2 MiB point ran fast in the take of this stage). [bottlenecks.md](../p4-baseline/bottlenecks.md) B-5. Why 8 KiB blocks stay under the bound is not examined.

**Consequence for P4.** The block-size sweeps pin `max_message_size` at 7 MiB (the most a 1 KiB block allows is 7.8 MiB). A
configuration with a bound close to the working set is a way to a collapse that the library does not warn of.
