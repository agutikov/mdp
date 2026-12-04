# F-040 — raw UDP one-way with several unpaced senders never ends, and a failed run holds the runner for minutes after its limit

**Kind:** limitation (measurement of the raw UDP baseline), and a runner behaviour. **Status:** confirmed (`tools/witnesses/F-040`), open: found by P4-S6. Related: F-020 (the same baseline overrun behind the shim), F-031.

`udp_mmsg` one-way senders are unpaced and the receiver ends when every sender's end marker has arrived (`--expect-sources N`). With four senders into one receiver (`topology_iops`, N:1) the
kernel drops datagrams on the receiver's socket, an end marker is among them, and the receiver waits for it: the runner's limit (70 s: duration, drain and grace) ends the run as `failed`
(5 of 5 repeats). `peers_iops` (N senders, 1 to 64): 1 sender 5 of 5 complete, 2 senders 4 of 5, 4, 8, 16, 32 and 64 senders the one repeat taken failed the same way (the repeats were not taken
again: see below). The framed TCP baseline and the library end in every such run. No row of the raw UDP baseline exists for N:1 one-way above 2 senders.

**The runner's hold.** A failed run does not release the runner at the limit: it was released after 2, 2.7, 4, 6.8 and 12 minutes (the last by interrupting the `perf stat` children by hand; the status times of the failed runs
of `peers_iops` repeat 1 are the record). The runner's children at that time were `perf stat -p PID` on `udp_mmsg` processes the runner had killed and that stayed zombies, waiting for the runner's join of the collectors.
Not examined further (a limit of the runner: P3 tooling, not changed here). It makes each failed point cost minutes, which is why S6 took the failing raw UDP points once.

```
$ tools/witnesses/F-040/run.sh
udp_mmsg N:1 one-way: run failed: yes; reason is the receiver still running at the limit: yes; sender summaries written: 4 of 4; the runner took longer than 100 s: yes
```

**Consequence for P4.** S6's one-way N:1 curve has the raw UDP baseline at 1 and 2 senders only; the ceiling reference for more senders is framed TCP. A paced raw UDP sender or an end marker sent several times would end the run; not done (the baseline is as P3 left it).
