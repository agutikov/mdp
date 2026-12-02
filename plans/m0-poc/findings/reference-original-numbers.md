# Reference numbers of the original (not a baseline)

**packets/s on the wire, not goodput (Q-003).** The original neither
retransmits data nor queues received messages (F-002, F-003); these numbers say
only how fast datagrams moved. They are taken for orientation and are not a
baseline for P4.

Command: `tools/witnesses/reference/run.sh 8 3` (1:1, default settings: sender
generates 1024-byte data packets as fast as it can; the first and last second
of each 8 s run are dropped; mean of per-second printed rates).

Machine at the time: Intel Core i9-14900HX (hybrid: P-cores 0-15 with SMT,
E-cores 16-31), Linux 7.3.4, cpufreq driver `intel_pstate`, **governor
`powersave`** (`/sys/devices/system/cpu/cpu0/cpufreq/scaling_governor`), turbo
enabled (`no_turbo` = 0), frequencies not pinned. **The host's `lo` carries a
netem qdisc with 1 % loss** (`tc qdisc show dev lo`: `netem ... loss 1%`): every
loopback datagram, including these, goes through it. Neither was changed
(read-only host rules).

Core placement: "pinned" = receiver process on CPUs 2,4 and sender process on
6,8 (`taskset`, four different physical cores, no SMT siblings shared; each
process has two threads sharing its mask); "unpinned" = scheduler's choice.

| Run | sender tx | receiver rx on the wire | receiver data packets |
| --- | --- | --- | --- |
| pinned #1 | 0.638 Mpkt/s, 635 MiB/s | 0.586 Mpkt/s, 583 MiB/s | 0.586 Mpkt/s |
| pinned #2 | 0.629 | 0.579 | 0.579 |
| pinned #3 | 0.642 | 0.590 | 0.590 |
| unpinned #1 | 0.640 | 0.588 | 0.588 |
| unpinned #2 | 0.639 | 0.587 | 0.587 |
| unpinned #3 | 0.638 | 0.586 | 0.586 |

About 8 % of the sent packets do not arrive; 1 % is the netem loss, the rest
is not attributed (nothing retransmits, so nothing makes it up). "Receiver rx"
counts every datagram the receiver read; "receiver data packets" counts its data
datagrams. Re-take with the command above; the numbers vary with governor,
temperature and the host's loopback configuration, and the governor and `lo`
qdisc must be checked again before anything is compared with them.

To remove the loss on `lo` the owner would run (not run here):
`sudo tc qdisc del dev lo root`.
