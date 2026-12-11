# Performance

**Orientation, not a specification.** One laptop (Intel i9-14900HX, Linux 7.3, mains power, `performance` governor, a desktop session running), processes talking over the loopback interface, runs of a few seconds, medians of 3 to 6 rounds. The host capped socket buffers at 4 MiB. Checksum off. Measured at commit `7467788882a2`. Of the code changed since, `stop()` waits for its closing notices, which acts only while a context closes, and settings that were alternatives to the measured defaults are removed; the figures were not taken again. Expect other figures on another machine, and very likely another picture over a network.

## One way, one sender and one receiver

Messages a second between two processes. The comparison programs are written for this measurement, one thread a side: **TCP** with a length before every message and **UDP** with `sendmmsg`, segmentation offload and receive coalescing, which neither confirms nor retransmits, both tuned; **SCTP** with bundling and 4 MiB buffers. MDP is its fastest of the single-message calls, the batch calls and a benchmark program, at the default configuration except the block size. MDP had 4 CPUs for the pair, as it runs a thread of its own beside the application's on each side; the other programs had 2.

**The application neither writes nor reads the payload** (what the transport itself costs):

| Message | Block size, messages open | MDP | TCP | UDP, unreliable | SCTP | MDP of TCP |
| --- | --- | --- | --- | --- | --- | --- |
| 1 KiB | 1 KiB, 4096 | 5.38 M | 9.90 M | 7.19 M | 1.37 M | 54 % |
| 4 KiB | 4 KiB, 1024 | 2.32 M | 3.40 M | 3.09 M | 891 571 | 68 % |
| 64 KiB | 8 KiB, 64 | 157 498 | 303 725 | 217 950 (13 % lost) | 78 793 | 52 % |
| 1 MiB | 8 KiB, 8 | 10 758 | 17 268 | 13 571 (28 % lost) | 6 534 | 62 % |

**The application writes and checks every byte** (a checksum of the application's own on both ends, which takes most of the time of a large message):

| Message | MDP | TCP | UDP, unreliable | SCTP | MDP of TCP |
| --- | --- | --- | --- | --- | --- |
| 1 KiB | 1.26 M | 1.71 M | 1.58 M | 810 693 | 74 % |
| 4 KiB | 419 738 | 449 628 | 442 732 | 315 829 | 93 % |
| 64 KiB | 27 418 | 27 407 | 27 119 | 22 503 | 100 % |
| 1 MiB | 1 734 | 1 717 | 1 705 | 1 487 | 101 % |

At 1 KiB `send()` with `receive()` moved 4.91 M messages a second at 798 ns of CPU a message (both sides), the batch calls 5.38 M at 625 ns; TCP used 165 ns.

## Requests and answers

A request and an answer of the same size, a message of one datagram, many open at once; the payload written and checked by the application, both latency and recovery histograms on. Requests a second and the 99th percentile of the round trip.

| Requests open | 4 KiB (4 KiB blocks) | p99 | 1 KiB (1 KiB blocks) | p99 |
| --- | --- | --- | --- | --- |
| 1 | 42 867 | 26.6 us | 56 412 | 29.7 us |
| 64 | 121 400 | 786 us | 157 134 | 590 us |
| 1024 | 213 275 | 7 340 us | 665 753 | 2 359 us |
| 64, 1 % of datagrams lost | 106 578 | 1 311 us | 142 579 | 1 180 us |

A 4 KiB message is one datagram only with `block_size` of 4 KiB or more, which needs a path MTU of 9000 on a real network; the loopback hides that.

## Where MDP is behind

* **TCP, in bulk.** TCP hands the kernel a byte stream and moves far more bytes a system call, with no unit of its own above the byte, and it promises less: bytes are acknowledged, no message has an outcome. MDP reaches 52 to 68 % of it where the application does not touch the payload. Where it writes and checks every byte it reaches 74 % at 1 KiB, 93 % at 4 KiB and is level from 64 KiB.
* **Raw UDP.** The unreliable program is faster where the payload is not touched; at the larger sizes it is also losing datagrams.
* **Memory.** Every context takes and writes its whole `memory_limit` (1 GiB by default) when it is made: two processes that exchange 4 KiB requests were about 2.0 GiB resident together. Set the key to what the peers need ([memory.md](memory.md)).
* **Small requests beside a very large transfer.** 4 KiB requests, 64 open, while the receiver also takes a 64 MiB message: 26 524 requests a second with a 99th percentile of 50 ms, against 121 400 and 0.8 ms without the transfer. The figure varies widely from run to run.
* **Large messages are uneven.** At 64 KiB and 1 MiB single runs fell to a fraction of the others, with datagrams sent again although nothing was dropped on purpose. There is no congestion control ([specification.md](specification.md)).

## Two settings that matter

* `latency_histograms` and `recovery_histograms` are off by default and cost rate when on: at 1 KiB through the batch calls with an untouched payload 3.66 M messages a second with them, 5.22 M without.
* The defaults of how the engine waits and gathers (`engine_idle`, `send_wait`, `receive_gather_pause`) were chosen for throughput over the loopback; no other value was better at every load measured ([options.md](options.md)).

## Not measured

* Anything over a network: a real MTU, adapter offloads, a real round trip, loss, reordering or congestion of a link.
* Another CPU, another kernel, a server, more than one host.
* Long runs: no figure here is of more than seconds, so nothing is said about memory or rate over hours.
* More than 16 peers at the rates above, the checksum on, other transports for requests and answers.
* A full, repeated benchmark with confidence bounds: these are short comparisons on a machine in use.
