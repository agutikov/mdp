# F-041 — one-way 1 KiB messages from several senders: the library's aggregate rate stays flat from 4 senders, the senders' shares are unequal and the kernel drops a tenth of the datagrams

**Kind:** limitation / performance (W-7, W-5). **Status:** confirmed (`tools/witnesses/F-041`), open: found by P4-S6 (`peers_iops`); the cause is not established (P4-S8).

`peers_iops` (one-way 1 KiB, closed loop, 8 CPUs, N senders into one receiver; orientation only, profile `balanced`): the aggregate rate of the library does not grow with the senders (247 thousand messages/s at 1, 233 at 2, 300 at 4, 321 at 8, 290 at 16,
253 at 32), the sharing falls (the jain index of the senders' rates 0.96 at 4, 0.88 at 8, 0.72 at 16, 0.58 at 32; at 32 the smallest source gets 0.40 and the largest 4.4 times the mean), and the kernel drops datagrams on the sockets
(0.06 to 0.14 per message sent from 2 senders up; the receiver's own refusal counter `rx_queue_full` rises with the senders: 0.12 million at 8, 3.6 million at 64) while the receiver's library threads are not above 0.7 busy (per-thread CPU over the run: send 0.5 to 0.7, receive 0.3 to 0.4). Framed TCP into the same receiver
reaches 1.28 million messages/s at 4 senders and holds it (J at least 0.99 to 32 senders). The receiver's resident size peaks at 275 to 886 MiB (from 2 to 64 senders) and the receiver of 64 senders warns "received messages are not consumed fast enough: dropping unconfirmed".

```
$ tools/witnesses/F-041/run.sh
32 senders: sources: 32; jain index below 0.8: yes; kernel drops above a tenth of the messages sent: yes
```

**What is not known.** Why the receiver's two threads, below 0.7 busy, do not take more; whether it is a lock, the wake-ups or the socket buffer (4 MiB granted of 16 MiB asked); the closed loop has no flow control (protocol-goals W-7). Not examined here.

**P4-S8.** With 16 senders the receiver's send thread (`mdp-send`) is the busiest library thread (0.68) and 95.7 % of its samples are `std::set`/`std::map` operations in `receiver_window::poll`: 3.14 microseconds of CPU per message against 1.93 with one sender, 7.6 confirmation entries again per message (F-046); `rx_queue_full` 0.34 million of 4.4 million messages. The unequal shares are not examined. [bottlenecks.md](../p4-baseline/bottlenecks.md) B-4, `results/profiles/oneway_senders16/`.
