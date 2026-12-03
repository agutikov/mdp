# P4-S3 results: MDP versus message size and MTU

State: **orientation only, profile=performance, governor=powersave** (AC on; O-100; read at the start and at the end of the stage, nothing changed).
Every number on this page is that. The tables of each sweep are `results/<sweep>.md` and `.csv` (per row: build commit, sweep file, repeats, range, IQR, spread,
fingerprint, eligibility, and the runs left out with the reason), produced by `python3 tools/bench/report.py runs --out results --orientation` (`--check` re-derives them
byte for byte from the git-ignored `runs/`). The tables below are read from those csv files; the columns the report does not carry (datagrams and confirmation bytes per
request, retransmissions, socket drops) are `python3 tools/bench/extras.py runs <sweep> --variants unoptimized` (the program is `tools/bench/extras.py`; it reads the same
runs, a run counts as in `ceilings.py`). Sweeps at their own spec (no `--quick`): 5 repeats of 10 s (bulk 20 s and 30 s), warm-up 2 s (4 s, 5 s), 4 CPUs (2, 4, 6, 8), loopback
(MTU 65536; the 1500 and 9000 forms are the block size alone, labelled loopback-only), release build `tools/bench_build.sh`. The noise bound of the classes is
`results/noise.json` (`reqresp` 6 %, `iops` 6 %, `bulk` 5 %): a ratio inside it is not told from noise. Every run of the stage carries the flag `power_state` and nothing
else that matters (no `dirty_tree`; `noisy_neighbour` and `collector_missing` runs are left out and listed). Every verdict of every counted run holds, so the library's
and the framed TCP's receiver rates are goodput in the sense of Q-003 (verified, once, drained), and `udp_mmsg` and iperf2 are wire rate; the label "orientation only" is the
governor's, not a verdict's.

## What was taken

| sweep | commit of the runs | variants taken here | runs taken | in the report | left out, and why |
| --- | --- | --- | --- | --- | --- |
| `reqresp_outstanding_mtu1500` (4 KiB, 1 KiB blocks, 1 to 4096 open) | `c473e7a49c9a`, `213877bb54f7` | library, `tcp_framed`, `udp_mmsg` | 195 | 174 | 15 excluded (`udp_mmsg` from 1024 open: `verdict_failed`; `tcp_framed` at 4096: `bounded_memory`; one `collector_missing`), 6 not run (`udp_mmsg` timeouts) : F-031 |
| `reqresp_outstanding_mtu9000` (4 KiB, 4 KiB blocks) | `c473e7a49c9a`, `213877bb54f7` | the same | 195 | 175 | 9 excluded, 11 not run: F-031 |
| `reqresp_write_outstanding`, `reqresp_read_outstanding` | `c473e7a49c9a` | library | 65 + 65 | 65 + 65 | none |
| `reqresp_size` (64 B to 64 KiB, 64 open) | `c473e7a49c9a` | library, `tcp_framed`, `udp_mmsg` | 90 | 83 | 1 excluded (`collector_missing`), 6 not run: `udp_mmsg` at 64 KiB (5, F-031) and one record that failed its schema (F-032, fixed) |
| `reqresp_size_boundary` (4096 against 4160) | `c473e7a49c9a` | library, `tcp_framed` | 20 | 19 | 1 `collector_missing` |
| `msgsize_iops` (64 B to 1 KiB) | `a1763310baf1` (S1), `c473e7a49c9a` | library (the baselines are S2's) | 25 here, 25 in S1 | 124 of 175 (all variants) | iperf2 (`collector_missing`), 1 library run at 256 B in S1 (`noisy_neighbour`); one run failed its record (F-029) and was taken again |
| `msgsize_bulk` (1 MiB, 4 MiB; 1 KiB blocks) | `a1763310baf1` (S1), `c473e7a49c9a` | library | 10 here | the library at 1 MiB (10 runs) | the library at 4 MiB (10 runs, `bounded_memory`, F-027) |
| `msgsize_bulk_large` (4 to 64 MiB; 4 KiB blocks) | `c473e7a49c9a` | library (the baselines are S2's) | 15 | 15 | none |
| `msgsize_bulk_8k` (new: 1 MiB to 256 MiB; 8 KiB blocks) | `c473e7a49c9a` | library, `tcp_framed` | 40 | 37 | 3 `tcp_framed` runs at 1 MiB (`collector_missing`) |
| `blocksize_iops`, `blocksize_bulk` (new: block 1, 4, 8 KiB; `max_message_size` 7 MiB) | `975e2ede86c4` | library | 15 + 15 | 15 + 15 | none; the first form of `blocksize_bulk` (4 MiB) was discarded, F-033 |
| `cores_iops` (the `original` at 4 CPUs) | `c473e7a49c9a` | `original` | 5 | none: packets per second only, never in a median | see "Variants" |

The runs of commit `c473e7a49c9a` and `213877bb54f7` are one source: the commits between them change `plans/STATUS.md` only; the library, `mdp_peer` and the baselines are the
same sources as at `a1763310baf1` (`git diff --stat a1763310baf1 975e2ed -- src include tools/bench/*.cc` is empty, so S1's library rows are the same program).
They were taken from a clone of the repository at that commit (a git-ignored scratch copy, its `runs/` copied into the repository's), because the shared tree carried another
agent's uncommitted tracked edits, which the runner flags `dirty_tree` and the report leaves out; the 142 clean runs of `reqresp_outstanding_mtu1500` already taken in the shared tree were copied in and the flagged and unfinished ones taken again. Three sweep files were added (`tools/bench/sweeps/`, coverage regenerated, `python3 tools/bench/coverage.py --check`)
because no ready sweep varied the block size or took 256 MiB (it needs 8 KiB blocks: 4 KiB blocks allow 127.2 MiB). Commands (the runner skips complete runs):

```
python3 tools/bench/run.py reqresp_outstanding_mtu1500 ; python3 tools/bench/run.py reqresp_outstanding_mtu9000
python3 tools/bench/run.py reqresp_write_outstanding ; python3 tools/bench/run.py reqresp_read_outstanding
python3 tools/bench/run.py reqresp_size_boundary ; python3 tools/bench/run.py reqresp_size
python3 tools/bench/run.py msgsize_iops --only variant=unoptimized ; python3 tools/bench/run.py msgsize_bulk --only variant=unoptimized
python3 tools/bench/run.py blocksize_iops ; python3 tools/bench/run.py blocksize_bulk
python3 tools/bench/run.py msgsize_bulk_large --only variant=unoptimized ; python3 tools/bench/run.py msgsize_bulk_8k
python3 tools/bench/run.py cores_iops --only variant=original --only value=4
python3 tools/bench/report.py runs --out results --orientation
```

## 0. The primary workload: 4 KiB request/response (Q-013)

Library (`unoptimized`) against `tcp_framed` and `udp_mmsg`, requests per second as the median of 5 repeats with the range over the median in brackets; round trip percentiles are the
histogram's buckets (steps of about 12 %), so two values that differ by one bucket are one bucket apart. A baseline point without a number failed its verdicts or did not end
(F-031). Table `p50 / p99 / p99.9` is the library's. Commands: `python3 tools/bench/report.py runs --out results --orientation` (tables) and the run commands above.

### MTU 1500 form (`reqresp_outstanding_mtu1500`: 1 KiB blocks, four per request)

| open | library req/s (spread) | p50 / p99 / p99.9 ms | cpu ns/req | tcp_framed req/s (spread) | p50 ms | udp_mmsg req/s (spread) | p50 ms | library / tcp_framed |
| --- | --- | --- | --- | --- | --- | --- | --- | --- |
| 1 | 700 (3.1%) | 1.18 / 2.36 / 2.62 | 263433 | 59136 (6.6%) | 0.0154 | 54098 (9.4%) | 0.0164 | 0.01 |
| 2 | 1350 (2.0%) | 1.18 / 2.36 / 2.62 | 174702 | 81583 (5.2%) | 0.0205 | 97385 (5.1%) | 0.0184 | 0.02 |
| 4 | 2568 (2.3%) | 1.31 / 2.62 / 2.62 | 119141 | 98800 (5.6%) | 0.0287 | 102582 (8.0%) | 0.0369 | 0.03 |
| 8 | 4773 (1.9%) | 1.31 / 2.62 / 2.88 | 80587 | 114784 (6.2%) | 0.0451 | 106352 (6.8%) | 0.0737 | 0.04 |
| 16 | 8915 (3.2%) | 1.57 / 2.88 / 3.15 | 56933 | 118584 (9.1%) | 0.0819 | 111370 (7.7%) | 0.131 | 0.08 |
| 32 | 16772 (5.1%) | 1.7 / 2.88 / 3.41 | 44341 | 132086 (11.8%) | 0.164 | 112598 (6.7%) | 0.18 | 0.13 |
| 64 | 31688 (6.1%) | 1.84 / 3.41 / 3.67 | 37349 | 144096 (12.6%) | 0.262 | 117098 (5.9%) | 0.328 | 0.22 |
| 128 | 65073 (6.3%) | 1.97 / 3.41 / 3.93 | 31818 | 140825 (8.2%) | 0.524 | 117295 (6.4%) | 0.721 | 0.46 |
| 256 | 74902 (21.5%) | 3.15 / 5.77 / 6.82 | 32070 | 139298 (5.6%) | 1.18 | 113551 (5.1%) | 1.84 | 0.54 |
| 512 | 89665 (7.1%) | 5.24 / 9.44 / 10.5 | 31518 | 147480 (3.3%) | 2.1 | 115951 (5.7%) | 3.93 | 0.61 |
| 1024 | 93032 (8.2%) | 9.44 / 15.7 / 18.9 | 31565 | 150673 (4.1%) | 3.93 | no number | - | 0.62 |
| 2048 | 88542 (13.4%) | 12.6 / 218 / 235 | 33521 | 155848 (4.4%) | 7.86 | no number | - | 0.57 |
| 4096 | 66665 (21.2%) | 18.9 / 738 / 940 | 35547 | no number | - | no number | - | - |


### MTU 9000 form (`reqresp_outstanding_mtu9000`: 4 KiB blocks, one per request)

| open | library req/s (spread) | p50 / p99 / p99.9 ms | cpu ns/req | tcp_framed req/s (spread) | p50 ms | udp_mmsg req/s (spread) | p50 ms | library / tcp_framed |
| --- | --- | --- | --- | --- | --- | --- | --- | --- |
| 1 | 735 (2.9%) | 1.18 / 2.36 / 2.36 | 223864 | 62473 (0.5%) | 0.0143 | 65091 (0.5%) | 0.0133 | 0.01 |
| 2 | 1413 (3.1%) | 1.18 / 2.36 / 2.36 | 152620 | 85063 (0.9%) | 0.0205 | 85944 (1.5%) | 0.0205 | 0.02 |
| 4 | 2654 (1.1%) | 1.18 / 2.36 / 2.54 | 104456 | 101632 (1.1%) | 0.0287 | 153201 (7.1%) | 0.0205 | 0.03 |
| 8 | 4861 (0.8%) | 1.31 / 2.62 / 2.62 | 75203 | 114467 (2.7%) | 0.0451 | 176760 (3.4%) | 0.0369 | 0.04 |
| 16 | 8732 (1.8%) | 2.36 / 2.88 / 2.88 | 52382 | 119313 (5.6%) | 0.0819 | 178669 (2.4%) | 0.0737 | 0.07 |
| 32 | 15974 (0.9%) | 2.36 / 2.88 / 3.15 | 37134 | 131579 (8.7%) | 0.164 | 185080 (4.3%) | 0.147 | 0.12 |
| 64 | 28656 (1.4%) | 2.62 / 3.15 / 3.41 | 28736 | 146353 (1.5%) | 0.262 | 189600 (5.9%) | 0.295 | 0.20 |
| 128 | 54973 (2.4%) | 2.62 / 3.41 / 3.67 | 22947 | 145784 (4.9%) | 0.524 | 190584 (1.4%) | 0.393 | 0.38 |
| 256 | 94955 (0.6%) | 2.88 / 3.67 / 4.19 | 20325 | 143624 (0.5%) | 1.18 | 190721 (0.8%) | 0.721 | 0.66 |
| 512 | 130219 (0.7%) | 3.67 / 5.77 / 6.29 | 19645 | 151162 (0.6%) | 2.1 | 191927 (0.5%) | 1.44 | 0.86 |
| 1024 | 143666 (0.7%) | 6.82 / 9.44 / 10.5 | 19627 | 156170 (0.6%) | 3.93 | no number | - | 0.92 |
| 2048 | 143293 (0.8%) | 13.6 / 18.9 / 18.9 | 19827 | 160681 (0.2%) | 7.34 | no number | - | 0.89 |
| 4096 | 142289 (0.6%) | 29.4 / 33.6 / 33.6 | 20013 | no number | - | no number | - | - |


Read as: the round trip is a closed loop, so requests per second is open requests over the round trip, and the library's round trip has a floor of 1.2 ms at one open request
(p50 1.18 ms against 0.015 ms for both baselines: the sender thread's 1 ms sleep when idle, F-008; the `confirm` and round trip floors are the same). The rate of the library
therefore grows about linearly with the number of open requests up to 128 (700, 1350, 2570, 4770, 8920, 16 800, 31 700, 65 100 in the 1500 form), while `tcp_framed` is at 59 000 with one open and 144 000
with 64. The ratio library over `tcp_framed` is 0.01 at one open, 0.20 to 0.22 at 64 and 0.92 (9000 form) or 0.62 (1500 form) at 1024.

### Extras of the primary workload (library; `python3 tools/bench/extras.py runs reqresp_outstanding_mtu1500 reqresp_outstanding_mtu9000 --variants unoptimized`)

Whole-run counters of both processes divided by the requests sent; `retx` is the data datagrams sent again, `dup blocks` those received again (the first copy had arrived), `drops` the
datagrams the kernel dropped on the two sockets (collector `sockets.drops`).

| form | open | datagrams / request | confirmation bytes / request | retx | dup blocks | retransmitted share of bytes | socket drops / request |
| --- | --- | --- | --- | --- | --- | --- | --- |
| 1500 | 1 | 11.1 | 209.9 | 0 | 0 | 0 | 0 |
| 1500 | 64 | 8.20 | 104.8 | 0 | 0 | 0 | 0 |
| 1500 | 512 | 8.19 | 105.1 | 0 | 0 | 0 | 0 |
| 1500 | 1024 | 8.21 | 105.6 | 4181 | 739 | 0.018 % | 0.0027 |
| 1500 | 2048 | 8.40 | 110.4 | 164 000 | 35 540 | 1.27 % | 0.146 |
| 1500 | 4096 | 8.86 | 122.8 | 439 200 | 95 760 | 3.88 % | 0.51 |
| 9000 | 1 | 4.85 | 199.8 | 0 | 0 | 0 | 0 |
| 9000 | 64 | 2.10 | 101.3 | 0 | 0 | 0 | 0 |
| 9000 | 1024 | 2.05 | 99.6 | 0 | 0 | 0 | 0 |
| 9000 | 2048 | 2.05 | 99.65 | 101 | 0 | 0.007 % | 0.00007 |
| 9000 | 4096 | 2.05 | 99.63 | 123 | 0 | 0.008 % | 0.00008 |

(`results` carry no such columns; values are the medians of the 5 repeats of `extras.py`, which prints every sweep at every point.)

### Read and write forms (`reqresp_read_outstanding`, `reqresp_write_outstanding`; 4 KiB blocks; library only: the baselines answer with the request's size)

| open | same-size req/s | write (4 KiB request, 64 B answer) req/s (spread) | p50 / p99 ms | cpu ns/req | read (64 B request, 4 KiB answer) req/s (spread) | p50 / p99 ms | cpu ns/req |
| --- | --- | --- | --- | --- | --- | --- | --- |
| 1 | 735 | 778 (1.9%) | 1.18 / 2.36 | 205678 | 786 (2.7%) | 1.18 / 2.36 | 206173 |
| 2 | 1413 | 1504 (3.4%) | 1.18 / 2.36 | 130204 | 1547 (2.6%) | 1.18 / 2.36 | 131532 |
| 4 | 2654 | 2868 (3.6%) | 1.18 / 2.36 | 91046 | 2939 (3.3%) | 1.18 / 2.36 | 92598 |
| 8 | 4861 | 5233 (3.4%) | 1.31 / 2.62 | 62972 | 5321 (1.4%) | 1.18 / 2.62 | 66219 |
| 16 | 8732 | 9256 (3.1%) | 1.44 / 2.62 | 44996 | 9310 (2.9%) | 1.44 / 2.88 | 44732 |
| 32 | 15974 | 16693 (1.7%) | 2.36 / 2.88 | 30914 | 17603 (1.1%) | 2.36 / 2.88 | 30882 |
| 64 | 28656 | 29992 (1.9%) | 2.36 / 3.15 | 23723 | 32736 (3.3%) | 2.36 / 3.15 | 23560 |
| 128 | 54973 | 61118 (4.6%) | 2.36 / 3.15 | 17911 | 63635 (1.8%) | 1.7 / 3.15 | 18634 |
| 256 | 94955 | 99097 (0.9%) | 2.62 / 3.41 | 15750 | 103016 (0.5%) | 2.88 / 3.41 | 16540 |
| 512 | 130219 | 146799 (0.4%) | 2.88 / 4.72 | 14969 | 148502 (0.8%) | 3.41 / 5.24 | 15572 |
| 1024 | 143666 | 178547 (0.7%) | 3.93 / 6.82 | 14758 | 179555 (1.0%) | 5.77 / 7.86 | 15201 |
| 2048 | 143293 | 182963 (1.3%) | 4.72 / 10.5 | 14810 | 182432 (1.2%) | 11.5 / 14.7 | 15188 |
| 4096 | 142289 | 182519 (0.5%) | 4.72 / 13.6 | 14831 | 181338 (1.4%) | 23.1 / 27.3 | 15320 |


The write and read forms (one 4 KiB message and one 64 B message per request) are alike: 778 and 786 requests/s at one open (same floor), 182 000 and 181 000 at 4096, 1.27 and 1.28
and 1.27 times the same-size form's 143 000, at 14.8 and 15.3 microseconds of CPU per request against 20.0: the second 4 KiB message costs about 5 microseconds of CPU per request and about
40 000 requests per second. No retransmission to speak of (at most 1546 data datagrams in a run at 4096 open, 0.07 % of the bytes; read form 33).

## 1. Small messages (`iops`): one-way, 64 B to 1 KiB (1 KiB blocks)

Message/s as the median of the runs counted (the library's rows pool S1's 5 repeats and this stage's 5, taken on the same program: 10 runs, 9 at 256 B); iperf2's numbers are S2's
(`python3 tools/bench/ceilings.py runs msgsize_iops --variants tcp_framed,udp_mmsg,udp_raw,iperf_tcp,iperf_udp`). Command of the library rows: `python3 tools/bench/run.py msgsize_iops --only variant=unoptimized`.

| size | library (spread) | tcp_framed | udp_mmsg | udp_raw | iperf2 TCP | iperf2 UDP | library / tcp_framed | library cpu ns/msg | tcp_framed cpu ns/msg |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| 64B | 425203 (1.3%) | 616642 | 986950 | 890107 | 723444 | 612805 | 0.69 | 4988 | 2206 |
| 128B | 424583 (1.3%) | 598240 | 960246 | 861217 | 752943 | 613003 | 0.71 | 5061 | 2294 |
| 256B | 421277 (1.4%) | 580269 | 918280 | 815418 | 716794 | 613440 | 0.73 | 5206 | 2401 |
| 512B | 407614 (1.8%) | 527472 | 857205 | 736154 | 705572 | 613157 | 0.77 | 5566 | 2699 |
| 1KiB | 341759 (5.7%) | 467921 | 696561 | 616630 | 667176 | 613519 | 0.73 | 6557 | 3225 |


Packets per second on the wire (`extras.py`, sender): the library sends 425 thousand datagrams a second at 64 B and 345 thousand at 1 KiB (1.05 and 1.06 datagrams per message: the
rest are confirmation datagrams, 51 to 54 confirmation bytes per message), `udp_mmsg` 0.99 and 0.70 million, `udp_raw` 0.89 and 0.62. The library's latency tail is not an `iops` metric
here (a one-way flood has no round trip; the `reqresp` tables above carry the tail). At 1 KiB the library retransmits (25 900 data datagrams in a run, 0.73 % of the bytes sent, 0.0073 datagrams
dropped by the kernel per message) at 0 % loss; at 512 B and below it does not.

Block size at 1 KiB messages (`blocksize_iops`; `python3 tools/bench/run.py blocksize_iops`): 341 028 (0.9 %), 337 495 (4.8 %), 343 498 message/s (0.5 %) for 1, 4 and 8 KiB blocks, CPU 6.6, 6.4 and
6.3 microseconds per message: no difference beyond the noise bound (a 1 KiB message is one datagram in each).

## 2. Large messages (`bulk`): goodput

Goodput in GB/s of payload (10^9 bytes), CPU in nanoseconds per payload byte; iperf2's TCP numbers (S2: 15.3 at 1 MiB, 14.9 at 4 and 16 MiB, 11.4 at 64 MiB) are a wire rate that does not fill, number or
check its data and are not compared with. Commands: the run commands above; `python3 tools/bench/ceilings.py runs msgsize_bulk msgsize_bulk_large --variants tcp_framed,iperf_tcp` for the baselines.

### One-way large messages, 1 KiB blocks (msgsize_bulk): goodput GB/s

| size | library (spread) | cpu ns/byte | tcp_framed (spread) | cpu ns/byte | library / tcp_framed | iperf2 TCP (S2) |
| --- | --- | --- | --- | --- | --- | --- |
| 1MiB | 0.752 (2.4%) | 2.856 | 1.823 (1.6%) | 1.047 | 0.41 | |
| 4MiB | no number (verdict failed) | - | 1.779 (1.9%) | 1.070 | - | |

### One-way large messages, 4 KiB blocks (msgsize_bulk_large): goodput GB/s

| size | library (spread) | cpu ns/byte | tcp_framed (spread) | cpu ns/byte | library / tcp_framed | iperf2 TCP (S2) |
| --- | --- | --- | --- | --- | --- | --- |
| 4MiB | 1.736 (1.2%) | 1.651 | 1.823 (2.8%) | 1.047 | 0.95 | |
| 16MiB | 1.681 (0.5%) | 1.698 | 1.763 (3.0%) | 1.083 | 0.95 | |
| 64MiB | 1.603 (1.0%) | 1.745 | 1.712 (2.6%) | 1.127 | 0.94 | |

### One-way large messages, 8 KiB blocks (msgsize_bulk_8k): goodput GB/s

| size | library (spread) | cpu ns/byte | tcp_framed (spread) | cpu ns/byte | library / tcp_framed | iperf2 TCP (S2) |
| --- | --- | --- | --- | --- | --- | --- |
| 1MiB | 1.800 (0.8%) | 1.438 | 1.824 (0.2%) | 1.044 | 0.99 | |
| 16MiB | 1.691 (0.3%) | 1.520 | 1.719 (0.6%) | 1.110 | 0.98 | |
| 64MiB | 1.608 (0.7%) | 1.564 | 1.677 (0.4%) | 1.136 | 0.96 | |
| 256MiB | 1.620 (0.9%) | 1.550 | 1.672 (4.0%) | 1.140 | 0.97 | |

### Block size, one-way 1 KiB messages (`blocksize_iops`): message/s

| block | library (spread) | cpu ns/msg |
| --- | --- | --- |
| 1KiB | 341028 (0.9%) | 6617 |
| 4KiB | 337495 (4.8%) | 6372 |
| 8KiB | 343498 (0.5%) | 6295 |

### Block size, one-way 1 MiB messages (`blocksize_bulk`, `max_message_size` 7 MiB): goodput GB/s

| block | library (spread) | cpu ns/byte |
| --- | --- | --- |
| 1KiB | 0.757 (1.2%) | 2.843 |
| 4KiB | 1.795 (1.4%) | 1.611 |
| 8KiB | 1.810 (1.5%) | 1.435 |


Retransmitted bytes at 0 % loss, receiver socket drops and reassembly memory (`python3 tools/bench/extras.py runs msgsize_bulk_large msgsize_bulk_8k blocksize_bulk --variants unoptimized`):

| point | datagrams / message | retx (data datagrams, whole run) | retransmitted share | socket drops / message |
| --- | --- | --- | --- | --- |
| 1 MiB, 1 KiB blocks | 1025 | 0 | 0 | 0 |
| 1 MiB, 4 KiB blocks (7 MiB bound) | 263 | 216 000 | 2.4 % | 6.3 |
| 1 MiB, 8 KiB blocks | 129 | 4535 | 0.10 % | 0.13 |
| 4 MiB, 4 KiB blocks | 1066 | 500 000 | 3.8 % | 40 |
| 16 MiB, 4 KiB blocks | 4204 | 309 000 | 2.5 % | 103 |
| 64 MiB, 4 KiB blocks | 16 660 | 194 000 | 1.6 % | 270 |
| 16 MiB, 8 KiB blocks | 2150 | 293 000 | 4.5 % | 97 |
| 64 MiB, 8 KiB blocks | 8391 | 138 000 | 2.3 % | 192 |
| 256 MiB, 8 KiB blocks | 33 540 | 139 000 | 2.3 % | 764 |

A message of 1 MiB is 1025 datagrams of 1 KiB blocks (1024 data plus confirmation) and 129 of 8 KiB: the 1 KiB form sends 0.74 million datagrams a second to reach 0.75 GB/s, the 8 KiB form
0.22 million to reach 1.8. The size at which the library changes from packet-rate-bound to bandwidth-bound: with 1 KiB blocks a large message stays packet-rate-bound at every size tested
(0.74 million datagrams a second, 0.75 GB/s, from 1 MiB; 4 MiB has no number, F-027); with 4 and 8 KiB blocks the goodput is 1.6 to 1.8 GB/s from 1 MiB up (the rate of the framed TCP, which is bound by
the payload's fill and check) and the packet rate falls with the block size (0.45 and 0.22 million a second): there the library is bandwidth (CPU) bound, not packet-rate bound. Between 1 KiB and 1 MiB there is no
one-way sweep (not tested); the request/response sweep fills it: the rate is flat at 28 000 to 32 000 requests/s from 64 B to 16 KiB (latency-bound at 64 open), then falls to 12 900 at 64 KiB
(1.68 GB/s of request and answer together, the bulk figure): the change lies between 16 KiB and 64 KiB. The profile that shows what bounds it is S8's: not tested here.

## 3. Request/response by message size and the size boundary (`reqresp_size`, `reqresp_size_boundary`; 64 open, 4 KiB blocks)

### Request/response by size, 64 open (answer of the request's size; blocks 4 KiB)

| size | library req/s (spread) | p50 / p99 ms | cpu ns/req | tcp_framed req/s | udp_mmsg req/s | library / tcp_framed |
| --- | --- | --- | --- | --- | --- | --- |
| 64B | 31951 (4.2%) | 2.36 / 2.88 | 17245 | 439219 | 767777 | 0.073 |
| 512B | 31090 (3.8%) | 2.36 / 2.88 | 18746 | 360003 | 573035 | 0.086 |
| 1KiB | 30668 (2.6%) | 2.36 / 2.88 | 20317 | 301131 | 443485 | 0.102 |
| 4KiB | 28788 (5.0%) | 2.36 / 3.15 | 28412 | 138980 | 185157 | 0.207 |
| 16KiB | 28205 (3.2%) | 2.36 / 3.41 | 63795 | 37802 | 46709 | 0.746 |
| 64KiB | 12851 (4.5%) | 4.72 / 7.34 | 222971 | 10846 | no number | 1.185 |

### 4096 against 4096 + 64 (4 KiB blocks, 64 open)

| size | library req/s (spread) | p50 / p99 ms | cpu ns/req | tcp_framed req/s (spread) |
| --- | --- | --- | --- | --- |
| 4KiB | 28759 (1.3%) | 2.62 / 2.88 | 27921 | 138621 (6.0%) |
| 4160B | 30165 (3.3%) | 2.62 / 3.15 | 31712 | 138315 (3.7%) |

The size boundary (W-12; the 4096 + 64 form is a request of two 4 KiB blocks): 2.10 datagrams per request at 4096 and 4.12 at 4160 (the second datagram of each message, both directions),
confirmation bytes per request 101.4 and 101.9, CPU per request 27.9 and 31.7 microseconds (+13.6 %), the rate 28 759 and 30 165 requests/s (+4.9 %, inside the 6 % bound, and not lower: the loop is latency-bound at 64 open
and the framed TCP does not differ either, 138.6 and 138.3 thousand). The second datagram costs CPU and wire, not rate, at this load.

## 4. Crossovers with framed TCP

Library over `tcp_framed` (ratio of the medians; above 1 the library is ahead; within 6 % of 1 is not told from it). Source: the tables above.

| class and axis | ratio | where it crosses 1 |
| --- | --- | --- |
| `reqresp`, open requests 1 to 2048, 4 KiB, 9000 form | 0.01, 0.02, 0.03, 0.04, 0.07, 0.12, 0.20, 0.38, 0.66, 0.86, 0.92, 0.89 | not in the range: the library approaches it (0.92 at 1024) and stays below; 4096 has no TCP number (F-031) |
| `reqresp`, open requests, 1500 form | 0.01 to 0.62 | not in the range; peak 0.62 at 1024, then falls (0.57 at 2048) as the datagram drops begin |
| `reqresp`, size 64 B to 64 KiB, 64 open | 0.07, 0.09, 0.10, 0.21, 0.75, 1.19 | between 16 KiB (0.75) and 64 KiB (1.19): the library is ahead from 64 KiB (12 851 against 10 846 requests/s) |
| `iops`, 64 B to 1 KiB | 0.69, 0.71, 0.73, 0.77, 0.73 | none: below at every size, CPU per message 2.0 to 2.3 times |
| `bulk`, 1 MiB, block 1 KiB / 4 KiB / 8 KiB | 0.41 / 0.98 / 0.99 | none: not above at any block size; 4 and 8 KiB blocks are within the 5 % bound of it at 1 MiB |
| `bulk`, 4 to 256 MiB, 4 KiB and 8 KiB blocks | 0.94 to 0.98 | none; 0.94 at 64 MiB (4 KiB blocks), 0.97 at 256 MiB (8 KiB blocks); CPU per byte 1.4 to 1.6 times |

## 5. Variants

* `original` (packets per second on the wire, unreliable data, not verified; Q-003): at 4 CPUs and 1 KiB datagrams the five repeats read 931 146, 921 558, 923 806, 927 782 and 931 322 packets/s at the sender (`python3 tools/bench/run.py
  cores_iops --only variant=original --only value=4`; the report keeps them out of every median: no run record). The library at 1 KiB sends 345 thousand datagrams/s, 0.37 times: the cost of the reliability (F-013 explained it) is in the
  same range as in P1a. The original takes no other size or parameter, so it has no curve.
* `unoptimized`: every table above. `tcp_framed`, `udp_mmsg`: the baselines where their sweeps carry them (S2 for the rest: `udp_raw`, iperf2).
* Raw UDP (`udp_raw`) and iperf2 are not repeated here: S2's rows.

## 6. What the data says (orientation only)

* **The primary workload.** In the 9000 form (one datagram a request) the library reaches 143 000 requests/s from 1024 open (0.92 of the framed TCP, 0.75 of `udp_mmsg`'s last number, at 512 open: 192 000) with a p50 of 6.8 ms and
  a p99.9 of 10 ms; it is **latency-bound below** that: 28 700 requests/s at 64 open (0.20 of TCP). In the 1500 form (four blocks a request) the best is 93 000 at 1024 open (0.62), and above 1024 it falls (66 700 at 4096, p99 0.74 s): the
  kernel drops datagrams (0.51 per request) and the sender sends 3.9 % of its bytes again. CPU per request is 19.6 (9000 form) and 31.5 (1500 form) microseconds at saturation against 10.4 and 9.8 for `tcp_framed` and `udp_mmsg`: about twice (9000 form) and three times (1500 form).
  The round trip of one open request is 1.18 ms against 0.015 (F-008): a request/response application with little parallelism pays that floor, the library's rate being open requests over it.
* **Forms.** A 4 KiB request with a small answer, and the reverse, are 1.27 to 1.28 times the same-size form's rate (182 000 against 143 000) at 14.8 and 15.3 microseconds of CPU per request.
* **MTU 1500 against 9000** (block 1 KiB against 4 KiB, loopback-only): 8.2 against 2.05 datagrams per request, 105 against 100 confirmation bytes per request (W-5: the bitmap of four blocks costs about 5 bytes more per request, the
  entry is one per message: about 0.05 confirmation datagrams per request at saturation, and about 3 more datagrams a request at one open request); the rate at 1024 open is 0.65 times (93 000 against 143 700).
  The MTU form is carried by the block size alone: a veth with the real MTUs is not run (section 7).
* **Small messages.** The library sends 0.42 million messages/s at 64 B falling to 0.34 million at 1 KiB, 0.69 to 0.77 of the framed TCP and 0.43 to 0.49 of `udp_mmsg`, at 2.0 to 2.3 times the CPU; no crossover. The block size does not
  matter for messages of 1 KiB.
* **Large messages.** With 1 KiB blocks the library is at 0.75 GB/s at 1 MiB (0.41 of the framed TCP) and has no number at 4 MiB (F-027). With 4 and 8 KiB blocks it reaches 1.6 to 1.8 GB/s (0.94 to 0.99 of the framed TCP) from 1 MiB
  to 256 MiB, with spreads under 1.5 %: the large-message cost is the block size (a 1 KiB block is a datagram and a call), as the packet rates show (0.74, 0.45, 0.22 million datagrams a second for 1, 4, 8 KiB). The 256 MiB message is 6.03 messages/s at 8 KiB blocks (1.62 GB/s) against 6.23 for the framed TCP; message completion time as a distribution is **not tested** (the run record has none).
* **0 % loss.** Retransmissions without loss are real and grow with the load: none up to 512 open (1500 form) and 1024 (9000 form) with 4 KiB requests, none at 512 B and below with one-way messages; 0.7 % of the bytes at 1 KiB one-way;
  1.6 to 4.5 % of the bytes at 4 MiB and above (4 and 8 KiB blocks), with 40 to 764 datagrams dropped by the kernel per message. Almost all are first copies the kernel's receive buffer dropped (`dup blocks` are 0 except in the
  1500 form from 1024 open): the signature of a sender with no flow control (W-7).
* **Bound too close to the working set.** With `max_message_size` 4 MiB and 1 MiB messages in 4 KiB blocks, the 16 MiB reassembly bound is within a few messages of the working set and the run collapses to a tenth (F-033).
* **Packet-rate-bound to bandwidth-bound.** See section 2: with 4 and 8 KiB blocks at 1 MiB and up the library is bandwidth bound (1.6 to 1.8 GB/s); with 1 KiB blocks it stays packet-rate bound; for 4 KiB request/response the
  change lies between 16 KiB and 64 KiB. S8's profiles are not taken.

## 7. Not run, and not tested

| row | why | command, after the owner's cycle |
| --- | --- | --- |
| MTU 576 | out of the matrix: a 1 KiB block with its headers is a datagram of 1072 bytes (`sweeps/COVERAGE.md`) | none |
| MTU 1500 and 9000 as real veth MTUs: `mtu_netns` (one-way 1 KiB), `reqresp_outstanding_netns` (primary workload) | not run (environment not confirmed): the runner refuses: `tools/env/netns.sh --mtu 9000 check differs (exit 1): FAIL: namespace mdp-a is absent`; no library setting reaches an MTU: the library reads the interface's and the route's, so the loopback's 65536 cannot be made 1500 without root | cycle in `tools/env/README.md` ("The owner's cycle"), then `python3 tools/bench/run.py mtu_netns` and `python3 tools/bench/run.py reqresp_outstanding_netns` |
| MTU 65536 (loopback native) with 8 KiB blocks | covered as the block-size sweeps (the loopback is MTU 65536 there) | none |
| offload on/off (`offload_iops`, `reqresp_offload`) | not run (environment not confirmed), as S2 | `python3 tools/bench/run.py offload_iops`, `python3 tools/bench/run.py reqresp_offload` |
| socket buffers 128 KiB to 16 MiB (`sockbuf_iops`, `reqresp_sockbuf`; no bulk sweep) | not run (environment not confirmed): `FAIL: net.core.rmem_max: 4194304, expected 131072`; every run above has the library's default (16 MiB asked, 4 MiB granted by `net.core.rmem_max`, warned at start and in the stats) | `sudo tools/env/sysctl.sh --buffers 33554432 up`, `python3 tools/bench/run.py sockbuf_iops`, `python3 tools/bench/run.py reqresp_sockbuf`, `sudo tools/env/sysctl.sh down` |
| bulk by socket buffer | no sweep (the files cover one-way 1 KiB and 4 KiB request/response) | not tested |
| message sizes 2 KiB to 512 KiB one-way | no sweep (the `iops` class stops at 1 KiB, `bulk` starts at 1 MiB) | not tested |
| `udp_mmsg` at 1024 open and above, at 64 KiB; `tcp_framed` at 4096 open | no number (F-031) | `tools/witnesses/F-031/run.sh` |
| message completion time distribution | the run record carries none | not tested |
| `original` at sizes or MTUs other than 1 KiB | it takes no parameter | none |

## 8. Found

Filed (register, witness): F-031 (baselines' closed loop at the top of the range), F-032 (softirq counter wrap in the collectors, **fixed** in this stage: `tools/collect/kernelnet.py`, regression `tests/collect/test_kernel.py`),
F-033 (reassembly bound a few messages deep collapses the 4 KiB-block rate). Seen again: F-029 (once), F-027 (4 MiB with 1 KiB blocks, as S1), F-008 (the floor of the round trip at one open request). Not met: F-022 (the library's 1 KiB
one-way point reads 5.7 % spread over 10 runs here, inside the bound), F-030 (not a sweep of this stage). The block-size sweeps pin `max_message_size` (7 MiB); the sweep files added are in `tools/bench/sweeps/`.

## For the next stage

* The ceilings to compare against are S2's and this page's baseline rows; the library rows of `reqresp_outstanding_mtu9000` and `msgsize_bulk_8k` are the ones to read against them. S4 (loss) needs the library's behaviour at 0 %
  loss above 1024 open (1500 form) as its reference: retransmissions and drops already happen there.
* The library's rate in the primary workload is latency-bound below about 256 open requests (F-008): any figure of S5 that reads a rate at 64 open reads the 1 ms loop, not the data path.
* Do not use `udp_mmsg` above 512 open requests or `tcp_framed` at 4096 as a reference (F-031); do not compare library rows at 4 MiB with 1 KiB blocks (F-027).
