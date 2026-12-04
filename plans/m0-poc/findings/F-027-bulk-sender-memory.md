# F-027 — the library's sender fails `bounded_memory` at 4 MiB messages (`msgsize_bulk`)

**Kind:** performance / limitation (the library as left by P1; nothing is changed, R-9). **Status:** confirmed
(`tools/witnesses/F-027`), open; found by P4-S1 (`msgsize_bulk`, the 4 MiB point, 5 repeats of 5).

At 1 MiB the sweep's library rows pass every verdict. At 4 MiB (the same CPU budget, `block_size` 1 KiB, `max_message_size` max)
every repeat of the library fails the sender's `bounded_memory`: *unexplained memory grows 4818.64 MiB over the last third
(560 samples, 2464 messages), limit 32.00 MiB* (first repeat; the other four are alike in kind). The sender's other verdicts pass
(`loss_accounting`: 7418 sent, all confirmed; the drain completes; no library error), so the run's data is complete and the
report leaves the point out of its numbers (`runs not in the numbers`, flag `verdict_failed`). The same point for the raw UDP
baseline `udp_mmsg` fails the same verdict with another reading (*resident memory 133.40 MiB above the bound 101.12 MiB*,
the bound of a 4 MiB message is tight for a program with no library) and for `tcp_framed` and iperf2 it does not.

```
$ tools/witnesses/F-027/run.sh
sender bounded_memory: fail: unexplained memory grows N MiB over the last third (N samples, N messages), limit 32.00 MiB
```

**What is not known.** Where the growth is. The queue limit of the library is a count of messages (`limit_enqueued_messages`
100000 in the verdict's evidence), not a number of bytes, so a sender that outruns the network can hold many 4 MiB messages; the
growth could be that queue, the allocator not returning freed blocks, or both. Not established: the profile of the memory is
P4-S8's. The bound of the verdict for `udp_mmsg` (which has no queue) says the verdict's allowance for a 4 MiB message deserves a
look as well.

**P4-S8.** The growth is the queue the generator fills, not a leak: `bulk_4mib_1k` holds 14.5 GiB at the requester (the harness's closed loop keeps 4096 messages open; the library bounds its queue by a count of messages) and `bulk_4mib_1k_window4` (`--outstanding 4`) holds 32 MiB at the same 133 messages/s
(orientation only, profile `balanced`; [bottlenecks.md](../p4-baseline/bottlenecks.md) B-6, `results/profiles/bulk_4mib_1k/`). The allocator's share is not separated. The verdict's allowance for a 4 MiB message is not examined.

**Consequence for P4.** No library number exists for 4 MiB messages in `msgsize_bulk` (every row ineligible, listed); the bulk
class's noise bound (`results/noise.json`) rests on the 1 MiB points of the library and on the baselines.
