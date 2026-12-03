# P4-S2 results: raw baselines

State: **orientation only, profile=performance, governor=powersave** (AC on; O-100; read at the start and at the end of the stage, nothing changed).
Every number on this page is that. Tables of the sweeps: `results/<sweep>.md` and `.csv` (per row: build commit, sweep file, repeats, range, IQR,
spread, fingerprint, eligibility), produced by `python3 tools/bench/report.py runs --out results --orientation` (`--check` re-derives them byte for byte from the
git-ignored `runs/`). The rows below are `python3 tools/bench/ceilings.py runs <sweep> --variants <list>` (the baselines' complete runs: iperf2 is never eligible,
flag `collector_missing`, so it is read here and not in the report's medians). Sweeps at their own spec (no `--quick`): 5 repeats of 10 s (bulk 20 s and 30 s), warm-up 2 s
(4 s, 5 s), 4 CPUs (2, 4, 6, 8), loopback, release build `tools/bench_build.sh`. Noise bound: `results/noise.json` (`iops` 6 %, `bulk` 5 %); a ratio
inside it is not told from noise ([results/env.md](../../../results/env.md) section 7).

## What was taken

| sweep | commit | variants taken here | runs | in the report | left out, and why |
| --- | --- | --- | --- | --- | --- |
| `msgsize_iops` (64 B to 1 KiB) | `a1763310baf1` (S1) and `9ce03a2ba656` (`udp_raw`, this stage) | `tcp_framed`, `udp_mmsg`, `udp_raw`, `iperf_tcp`, `iperf_udp` (and the library, S3's) | 25 new | 99 of 150 | 50 iperf2 (`collector_missing`), 1 library at 256 B (`noisy_neighbour`, S1) |
| `msgsize_bulk` (1 MiB, 4 MiB) | `a1763310baf1` (S1) | `tcp_framed`, `udp_mmsg`, `iperf_tcp` | S1's | 20 of 40 | 10 iperf2; 10 `udp_mmsg` and library runs at 4 MiB (`bounded_memory`, F-027) |
| `msgsize_bulk_large` (4, 16, 64 MiB) | `9ce03a2ba656` | `tcp_framed`, `iperf_tcp` | 30 | 15 of 30 | 15 iperf2 (`collector_missing`) |
| `tcp_buffer_iops` (read buffer 64 B to 128 KiB) | `9ce03a2ba656` | `tcp_framed` | 25 | 25 of 25 | none |

The commits between `a1763310baf1` and `9ce03a2ba656` touch only the runner, the validation, findings and plans (S1, section 4); the baselines are the same sources.
Commands (the runner skips complete runs):

```
python3 tools/bench/run.py tcp_buffer_iops
python3 tools/bench/run.py msgsize_bulk_large --only variant=tcp_framed,iperf_tcp
python3 tools/bench/run.py msgsize_iops --only variant=udp_raw          # the others: S1 (results/env.md section 6)
python3 tools/bench/report.py runs --out results --orientation
```

The library (`unoptimized`) was not run in `msgsize_bulk_large`: its rows are S3's, and 4 MiB already fails `bounded_memory` (F-027).

## Class `iops`: one-way messages, 64 B to 1 KiB (million messages/s; cpu ns per message)

`python3 tools/bench/ceilings.py runs msgsize_iops --variants tcp_framed,udp_mmsg,udp_raw,iperf_tcp,iperf_udp` (spreads in the command's output and in `results/msgsize_iops.md`)

| size | `udp_mmsg` (32 per call) | `udp_raw` (1 per call) | `tcp_framed` | iperf2 TCP | iperf2 UDP | ceiling (largest) |
| --- | --- | --- | --- | --- | --- | --- |
| 64 B | 0.987 (1318) | 0.890 (1481) | 0.617 (2206) | 0.723 (1780) | 0.613 (1283) | **`udp_mmsg` 0.987** |
| 128 B | 0.960 (1433) | 0.861 (1574) | 0.598 (2294) | 0.753 (1691) | 0.613 (1285) | **`udp_mmsg` 0.960** |
| 256 B | 0.918 (1545) | 0.815 (1705; spread 13.2 %) | 0.580 (2401) | 0.717 (1796) | 0.613 (1306) | **`udp_mmsg` 0.918** |
| 512 B | 0.857 (1693) | 0.736 (1997) | 0.527 (2699) | 0.706 (1820) | 0.613 (1338) | **`udp_mmsg` 0.857** |
| 1 KiB | 0.697 (2078) | 0.617 (2495) | 0.468 (3225) | 0.667 (1969) | 0.614 (1390) | **`udp_mmsg` 0.697** |

Spreads (range / median): at most 6 % except `udp_raw` 256 B (13.2 %), iperf2 TCP 64 B, 128 B, 256 B and 1 KiB (7.8, 9.1, 8.2, 6.7 %) and `tcp_framed` 128 B (5.9 %).
Plot: `results/plots/msgsize_iops.throughput.svg` and `.cpu.svg` (all variants of the sweep, orientation label on it).

### Read-buffer sweep of the framed TCP, 1 KiB messages (`tcp_buffer_iops`; `python3 tools/bench/ceilings.py runs tcp_buffer_iops --variants tcp_framed`)

| read buffer | median msg/s | min .. max | spread | cpu ns per message |
| --- | --- | --- | --- | --- |
| 64 B | 345552 | 344925 .. 347533 | 0.8 % | 3725 |
| 512 B | 1137338 (two clusters) | 487531 .. 1155349 | **58.7 %** | 1657 |
| 4 KiB | 474187 | 465081 .. 484809 | 4.2 % | 3118 |
| 32 KiB | 483890 | 478936 .. 487592 | 1.8 % | 3111 |
| 128 KiB | 484266 | 481669 .. 490133 | 1.7 % | 3118 |

The 512 B row is F-030 (filed with a witness): four repeats near 1.14 million, one near 0.49 million in the sweep; a second take gave two fast and three slow repeats. Read it as two clusters, not
as a median; the fast cluster is above iperf2's TCP, so it is not a ceiling. Plot: `results/plots/tcp_buffer_iops.throughput.svg`.

## Class `bulk`: one-way large messages (GB/s of payload; cpu ns per byte)

`python3 tools/bench/ceilings.py runs msgsize_bulk --variants tcp_framed,udp_mmsg,iperf_tcp` and `... runs msgsize_bulk_large --variants tcp_framed,iperf_tcp`

| size | `tcp_framed` | `udp_mmsg` | iperf2 TCP | ceiling |
| --- | --- | --- | --- | --- |
| 1 MiB | 1.823 (1.047) | 0.664 (2.248) | 15.31 (0.105) | **iperf2 TCP 15.3** |
| 4 MiB | 1.822 (1.047) / S1: 1.779 (1.070) | none (`bounded_memory`, F-027) | 14.93 (0.111) / S1: 14.72 | **iperf2 TCP 14.9** |
| 16 MiB | 1.763 (1.083) | not run | 14.93 (0.110) | **iperf2 TCP 14.9** |
| 64 MiB | 1.712 (1.127) | not run | 11.38 (0.136; spread 7.8 %) | **iperf2 TCP 11.4** |

4 MiB was taken twice (S1's `msgsize_bulk` and this stage's `msgsize_bulk_large`, which has the MTU 9000 form with 4 KiB blocks; the baselines do not use the block): the medians are 2.4 % and
1.4 % apart, inside the bound of 5 %. Spreads of `tcp_framed` at most 3.0 %. Plots: `results/plots/msgsize_bulk.*.svg`, `results/plots/msgsize_bulk_large.*.svg`.

## What the data says (orientation only)

* **`iops`.** The raw one-way ceiling is batched UDP (`sendmmsg`/`recvmmsg`, 32 per call): 0.99 million messages a second at 64 B falling to 0.70 at 1 KiB, as the bytes cost. Batching
  buys 11 to 16 % of rate over one datagram per call (`udp_mmsg` / `udp_raw`: 1.11, 1.11, 1.13, 1.16, 1.13 for 64 B to 1 KiB, every ratio above the 6 % bound; the 256 B `udp_raw` point has a 13.2 % spread).
  The verified framed TCP is 0.47 to 0.62 million: 1.6 times below `udp_mmsg` at 64 B and 1.5 below at 1 KiB, and 0.70 to 0.85 times iperf2's TCP; its CPU per message is 1.5 to 1.7 times that of `udp_mmsg`.
  Its read buffer matters below 4 KiB only: from 4 KiB to 128 KiB the rate is flat (0.47 to 0.48 million, inside the bound), at 64 B it is 0.35 million; 512 B is F-030 and not a ceiling.
* **Crossovers among the baselines.** (a) `tcp_framed` against iperf2 UDP (one datagram per `sendto`): equal at 64 B (0.617 and 0.613), inside the bound at 128 B and 256 B (2.4 and 5.4 % below), below it from 512 B (0.527 against 0.613, 14 %).
  (b) `udp_raw` against iperf2 TCP: above at 64 B to 256 B (14 to 23 %), level at 512 B (0.736 against 0.706, inside the bound), below at 1 KiB (0.617 against 0.667, 7.5 %): the crossover lies between 512 B and 1 KiB. (c) `udp_mmsg` against iperf2 TCP: 1.36 times at 64 B, 1.04 at 1 KiB (inside the bound):
  the lead of batched UDP over TCP's wire rate disappears at 1 KiB. (d) iperf2 UDP is flat at 0.61 million at every size: it is bound by the one datagram per call, and `udp_raw` (same call pattern, with fill and check) is above it up to 512 B and level at 1 KiB (0.617 and 0.614).
  No crossover of `udp_mmsg` and `tcp_framed` in 64 B to 1 KiB: `udp_mmsg` is above everywhere.
* **`bulk`.** iperf2's TCP, which does not fill, number or check the data, holds 15 GB/s from 1 MiB to 16 MiB and 11.4 GB/s at 64 MiB (a spread of 7.8 % there). The verified `tcp_framed` is flat at 1.8 GB/s
  (1.82, 1.82, 1.76, 1.71 from 1 MiB to 64 MiB, a slow decline of 6 % that is above the bound) at 1.05 to 1.13 ns of CPU per byte against 0.105 to 0.136 for iperf2, so a goodput number that verifies is read against the framed rows and the wire rate is an upper bound
  nothing that checks its data approaches (how much of the 8 to 10 times is the CRC was not separated, as in S1). `udp_mmsg` reaches 0.66 GB/s at 1 MiB, 2.7 times below `tcp_framed`, and has no number at 4 MiB (F-027's verdict) and none above (no sweep takes it there: not tested).
  There is no crossover of `tcp_framed` and `udp_mmsg` in `bulk`: framed TCP is above at 1 MiB.
* **H5 (batching, CPU), where tested.** Batching of datagrams: yes, 11 to 16 % of rate and 9 to 17 % less CPU per message at 64 B to 1 KiB (`udp_raw` against `udp_mmsg`). Batching of frames in the framed TCP (`--batch`, `--cork`, `--nodelay`) is **not tested**: no sweep varies them (the sweeps pin the defaults, `batch=1`, `cork=0`, `nodelay=1`; read back in the baseline's `library_config`).

## Not run

| row | why | command, after the owner's cycle |
| --- | --- | --- |
| offload on/off (`offload_iops`, `reqresp_offload`) | not run (environment not confirmed): needs the namespaces and `tools/env/offload.sh` (root), O-067; the runner refuses: `tools/env/netns.sh --mtu 1500 check differs: namespace mdp-a is absent` | cycle in `tools/env/README.md` ("The owner's cycle"), then `python3 tools/bench/run.py offload_iops` and `python3 tools/bench/run.py reqresp_offload` |
| socket buffer sweep, UDP and iperf2 UDP (`sockbuf_iops`; 128 KiB to 16 MiB) | not run (environment not confirmed): the file asks `tools/env/sysctl.sh --buffers N check`, which reads `net.core.rmem_max` 4194304 and so fails at every value but 4 MiB; above it needs root; the runner refuses: `FAIL: net.core.rmem_max: 4194304, expected 1048576` | `sudo tools/env/sysctl.sh --buffers 33554432 up`, `python3 tools/bench/run.py sockbuf_iops`, `sudo tools/env/sysctl.sh down` |
| TCP socket buffer above 128 KiB (up to 16 MiB) | no sweep varies the TCP socket buffer (`tcp_buffer` is the application's read size, at most 128 KiB; `sockbuf` covers the UDP and iperf2 variants only, and the iperf2 TCP window is not in its list) | not tested |
| veth ceilings, MTU 576/1500/9000 as veth MTUs | not run (environment not confirmed), as S1 | `python3 tools/bench/run.py mtu_netns` after the cycle |
| raw UDP through the loss shim | not run: F-020, O-090 | not in this stage |
| `udp_mmsg` at 16 MiB and 64 MiB; framed TCP with batching on/off | not tested (no sweep) | see above |

## Found

F-030 (the 512 B read buffer of the framed TCP in two clusters, open). Open, met again: F-027 (`udp_mmsg` at 4 MiB fails `bounded_memory`, so the UDP bulk curve stops at 1 MiB), F-029 (did not appear in this stage's 80 runs), F-022 (library, not taken here). Defaults: O-104.
