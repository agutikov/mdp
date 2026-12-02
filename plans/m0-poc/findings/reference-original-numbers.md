# Reference numbers (not a baseline)

**packets/s on the wire, not goodput (Q-003).** The original neither
retransmits data nor queues received messages (F-002, F-003); its numbers say
only how fast datagrams moved. They are taken for orientation and are not a
baseline for P4. They were re-taken in P1-S9 because the first set (P1-S1) was
taken while the host's `lo` carried a netem qdisc with 1 % loss; the owner has
removed it.

## Conditions of the second set

- Host: Intel Core i9-14900HX (hybrid: P-cores 0-15 with SMT, E-cores 16-31),
  Linux 7.3.4, cpufreq driver `intel_pstate`, **governor `powersave`**
  (`/sys/devices/system/cpu/cpu0/cpufreq/scaling_governor`), turbo enabled
  (`no_turbo` = 0), frequencies not pinned. Nothing was changed (read-only host
  rules); the script prints these before every run.
- `tc qdisc show dev lo`: `qdisc noqueue 0: root refcnt 2` (no netem).
- **Build type of both builds: Meson default `buildtype=debug`, optimization 0**
  (`meson configure build/original/build` and `meson configure build` show it).
  The comparison of the original with the current build, and the question
  whether it is fair at this build type, is phase P1a stage A2 (F-013), not this file.
- Core placement: "pinned" = receiver process on CPUs 2,4 and sender process
  on 6,8 (`taskset`, four different physical cores, no SMT siblings shared; each
  process has two threads sharing its mask); "unpinned" = scheduler's choice.

## Original build

Command: `tools/witnesses/reference/run.sh 8 3` (1:1, default settings: sender
generates 1024-byte data packets as fast as it can; the first and last second of
each 8 s run are dropped; mean of per-second printed rates).

| Run | sender tx | receiver rx on the wire | receiver data packets |
| --- | --- | --- | --- |
| pinned #1 | 0.685 Mpkt/s, 682 MiB/s | 0.636 Mpkt/s, 633 MiB/s | 0.636 Mpkt/s |
| pinned #2 | 0.669 | 0.621 | 0.621 |
| pinned #3 | 0.694 | 0.645 | 0.645 |
| unpinned #1 | 0.682 | 0.632 | 0.632 |
| unpinned #2 | 0.680 | 0.632 | 0.632 |
| unpinned #3 | 0.693 | 0.643 | 0.643 |

~~About 7 % of the sent packets still do not arrive with no netem on `lo`.~~
**Corrected in P1a-A2: nothing was lost.** The 7 % was a measurement artifact:
the mean included the receiver's first printed interval, which starts before
the sender does and is therefore partial; the kernel's UDP counters
(`/proc/net/snmp`, `RcvbufErrors`, `InErrors`) show no drop in the same runs.
`tools/witnesses/reference/run.sh` now drops the first two printed lines (the
zero line and the partial interval). The rows above are as taken; their
receiver columns are about 7 % low for that reason. Controlled numbers of both
builds at `buildtype=release`: `../open_questions/throughput-gap.md`. "Receiver rx" counts every datagram the receiver read; "receiver data
packets" counts its data datagrams. The numbers vary with governor, temperature
and the host's loopback configuration; the governor and `lo` qdisc must be
checked again before anything is compared with them.

## Current build, single runs (reference only; P4 measures this properly)

Command: `RCPU=2,4 SCPU=6,8 PEER=build/src/peer/mdp_peer tools/report_pair.sh
--profile <p> --expect-sources 1 -- --profile <p> --size <s> --duration 5s`,
pinned as above, one run each, **goodput** as the receiver's primary line (verified, drained):

| Profile, size | Primary metric (receiver) | Sender's own line (wire rate, counted from confirmations) |
| --- | --- | --- |
| `iops`, 64 B | 31251 msg/s, 0.0020 GB/s | 31285 msg/s |
| `iops`, 1 KiB | 24705 msg/s, 0.0253 GB/s | 25703 msg/s |
| `bulk`, 1 MiB | 0.1365 GB/s, 130 msg/s | 0.1359 GB/s |
| `bulk`, 4 MiB | 0.1370 GB/s, 32.7 msg/s | 0.1343 GB/s |

For orientation only: the original moves about 0.68 Mpkt/s of 1024-byte data
packets (no confirmation of data, no verification), the current build about
25 k messages/s of 1 KiB, each confirmed, delivered and verified; the two
numbers measure different things and do not make a ratio. F-013 is the open
question of where the difference goes; P1a-A2 takes it up.

To re-take: `tools/witnesses/reference/run.sh 8 3`, and the four commands above.
