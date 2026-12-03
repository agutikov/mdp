# P4-S4 results: loss and round trip time

State: **orientation only, profile=performance, governor=powersave** (AC on, read at the start of the stage; O-100). Every number on this page is that. Near the end the host went
to battery with the profile `low-power` (the runner flags it `power_state`, as it does the governor, and the report labels both alike): the 36 run folders of `loss_wide_shim` taken after
that (repeats 3 to 5: 26 completed runs and 10 that did not end) are not used and not in any table (moved out of `runs/`; the host came back to mains power afterwards with the profile `balanced`, so they were not taken again: a mix of profiles in one point would be worse than two repeats); every run that is in a table has `ac_online` true and profile `performance` in its fingerprint
(`python3 tools/bench/report.py runs --out results --orientation` writes the tables; `--check` re-derives them byte for byte from the git-ignored `runs/`). The tables of each sweep are
`results/<sweep>.md` and `.csv` (per row: build commit, sweep file, repeats, range, IQR, spread, fingerprint, eligibility, and the runs left out with the reason); the columns the
report does not carry are `python3 tools/bench/extras.py runs <sweep>` (datagrams, confirmation bytes, retransmissions per unit) and `python3 tools/bench/stalls.py runs <sweep>`
(stalls in the time series, the transfer's goodput; new in this stage), and the runs that did not end are `python3 tools/bench/unfinished.py runs <sweep>` (new). Sweeps at their own spec
(no `--quick`): 5 repeats of 10 s, warm-up 2 s, 4 CPUs (2, 4, 6, 8), loopback, release build `tools/bench_build.sh`, library commit `a0411596e25e` (the tree of the runs; the library
and `mdp_peer` are the sources of S3's runs). Noise bound of the classes: `results/noise.json` (`reqresp` 6 %, `iops` 6 %). No row is "eligible" (the label is the governor's, as in S3);
every verdict of every counted run holds.

## What was taken

| sweep | method | variants | runs taken | in the report | left out, and why |
| --- | --- | --- | --- | --- | --- |
| `reqresp_loss` (4 KiB request/response, 64 open, loss 0, 0.1, 1, 5 %) | library filter on both peers | library | 20 | 20 | none |
| `reqresp_burst_loss` (1 % mean, bursts of 1, 4, 16, 64 datagrams) | scripted drops of the library's filter | library | 20 | 20 | none |
| `reqresp_mixed_transfer_64mib`, `reqresp_mixed_transfer_256mib` (0 % loss: reference of H4) | none | library | 10 + 10 | 10 + 8 | 2 runs at 256 MiB: `placement` (the transfer's process ran on CPU 16, outside 2,4,6,8; the runner's own check) |
| `reqresp_mixed_loss` (new: 64 MiB transfer with loss 0.1, 1, 5 %) | library filter on all three processes | library | 15 | 15 | none |
| `loss_wide` (one-way 1 KiB, loss 0 to 90 %, 12 values) | library filter | library | 60 | 44 | 16 runs did not end (`timeout after 70 s`): all 15 at 50, 75, 90 % and one of five at 25 %: F-034 |
| `loss_wide_shim` (the same through `tools/udp_shim.py`) | shim in front of the responder | library only | 24 on mains power | 18 | 6 did not end (50, 75, 90 %, 2 repeats: F-034); repeats 3 to 5 not used (battery), see below |
| `loss_wide_shim` with `udp_mmsg`, `udp_raw` | shim | raw UDP | 0 | - | not run: F-020 (the unpaced raw sender overruns the shim: `tools/witnesses/F-020/run.sh`) |

Commands (the runner skips complete runs):

```
python3 tools/bench/run.py reqresp_loss ; python3 tools/bench/run.py reqresp_burst_loss
python3 tools/bench/run.py reqresp_mixed_loss ; python3 tools/bench/run.py reqresp_mixed_transfer_64mib ; python3 tools/bench/run.py reqresp_mixed_transfer_256mib
python3 tools/bench/run.py loss_wide ; python3 tools/bench/run.py loss_wide_shim --only variant=unoptimized
python3 tools/bench/report.py runs --out results --orientation
```

One sweep file and one tool change were added (O-110): `tools/bench/sweeps/reqresp_mixed_loss.toml` (no ready sweep combined the transfer with loss), and the plan gives the transfer's
sender the same loss filter as the requests (it had none, so its data was never dropped); the command lines of the existing mixed sweeps (loss 0) are unchanged
(`tests/bench/test_loss_tools.py`).

## Pinned parameters of every MDP row

Read from the runs' own record (`library_config` of `resp.json`): `packet_retransmission_timeout=200ms` (each further wait doubles, up to 64 times that: 12.8 s),
`retransmission_retry_limit=10`, `max_enqueued_packets=65536`, `max_confirmation_delay=10ms`, `block_size=4096` (1024 for the one-way 1 KiB rows), `checksum=off`, 16 MiB socket buffers asked
(4 MiB granted by `net.core.rmem_max`). There is no adaptive timeout in M0: wherever a row below is set by the 200 ms, the fixed timeout is what sets it.

## 0. The primary workload under loss (Q-013: 4 KiB request/response, 64 open, 9000 form)

`reqresp_loss`: requests per second as the median of 5 repeats (range over median in brackets); round trip percentiles are the histogram's buckets (steps of about 12 %: 218 104 us is the
bucket that holds 200 ms plus the loop). Commands: the run commands above; `python3 tools/bench/extras.py runs reqresp_loss`.

| loss | req/s (spread) | against 0 % | p50 / p99 / p99.9 ms | cpu us/req | datagrams/req | confirmation B/req | data datagrams sent again (run) | retransmitted share of bytes |
| --- | --- | --- | --- | --- | --- | --- | --- | --- |
| 0 | 28 592 (1.4 %) | 1.00 | 2.62 / 2.88 / 3.41 | 27.9 | 2.10 | 101.4 | 0 | 0 |
| 0.1 % | 24 828 (1.5 %) | 0.87 | 2.36 / 3.15 / 218 | 30.7 | 2.12 | 103.6 | 1 040 | 0.22 % |
| 1 % | 10 896 (3.6 %) | 0.38 | 2.36 / 218 / 218 | 44.3 | 2.26 | 115.9 | 4 184 | 1.8 % |
| 5 % | 2 677 (4.1 %) | 0.094 | 1.31 / 218 / 604 | 99.4 | 2.92 | 147.2 | 4 759 | 8.4 % |

Burst loss at a mean of 1 % (`reqresp_burst_loss`, scripted drops of the library's filter: `drop@1xN/period`; not a random chain, the Gilbert-Elliott chain has no substitute without netem):

| burst length | req/s (spread) | p50 / p99 / p99.9 ms | stalled samples of 100 ms | longest stall | retransmitted share of bytes |
| --- | --- | --- | --- | --- | --- |
| 1 | 10 723 (1.2 %) | 2.36 / 218 / 218 | 0 | 0 | 0.99 % |
| 4 | 10 806 (0.9 %) | 2.36 / 218 / 218 | 0 | 0 | 0.99 % |
| 16 | 10 666 (1.6 %) | 2.36 / 218 / 218 | 0 | 0 | 1.0 % |
| 64 | 10 296 (0.0 %) | 2.36 / 403 / 404 | 50.6 % | 304 ms | 1.05 % |

(`python3 tools/bench/stalls.py runs reqresp_burst_loss`: the series is sampled about every 100 ms; a stall shorter than that is not seen.)

Read as: the rate falls with the loss in proportion to the requests that need a second copy times a fixed 200 ms, because a closed loop of 64 open requests keeps a slot until its
request is answered: at 1 % the rate is 0.38 of the loss-free one, at 5 % 0.094. The median round trip is not touched (2.36 ms at 0.1 and 1 %): a request whose datagrams all arrive is
answered at once, whatever happens to its neighbours; the 99th percentile is one fixed timeout (218 ms) from 1 % and the 99.9th two (604 ms at 5 %: 200 ms and the doubled 400 ms).
The cost of a lost datagram is thus the same 200 ms at any loss rate and any burst length up to 16: the rates at 1 % mean loss are alike for bursts of 1, 4 and 16 (10.7 to 10.8 thousand) because
the same fraction of requests is hit. With bursts of 64 datagrams every 6 400 the whole window of open requests is hit at once: half of the 100 ms samples of the run carry no completed request, the
longest quiet stretch is 304 ms, and p99 rises to 403 ms (W-1: the loop stops with the oldest unconfirmed; W-2: the timeout sets the length). The overhead is small in bytes (1.8 % of the bytes
sent again at 1 %, 8.4 % at 5 %; 0.02 to 0.8 datagrams and 2 to 46 confirmation bytes more per request) and large in CPU per request (1.6 times at 1 %, 3.6 times at 5 %, the sender and
receiver's timer work and the lower rate over the same fixed costs).

### Round trip time: not run (environment not confirmed)

The rows with a round trip time (`reqresp_rtt`: native, 0.1, 0.5, 1, 5, 10, 50 ms, library and `tcp_framed`; the loss-by-RTT of the brief's step 0) need a veth pair and `tc netem`
(the delay of the library's filter shifts the data datagrams only and cannot be the path's round trip; framed TCP has none). The runner refuses them. After the owner's cycle
(`tools/env/README.md`, "The owner's cycle"; O-067):

```
python3 tools/bench/run.py reqresp_rtt
python3 tools/bench/run.py reqresp_loss_netns        # primary workload under loss 0, 0.1, 1, 5 %, library and tcp_framed, one netem
python3 tools/bench/run.py loss_wide_netns           # one-way 1 KiB, loss 0 to 90 %, library, udp_mmsg, tcp_framed
python3 tools/bench/run.py reqresp_heterogeneous
python3 tools/bench/report.py runs --out results
```

A loss-by-RTT grid has no sweep file (only single-parameter sweeps exist: R-3); it is added where S5 or the first netns results show an interaction. The native round trip
(loopback) is the table above: the 0.1 and 1 ms rows of the brief's step 0 are **not tested**.

## 1. Loss 0 to 90 %, one-way 1 KiB messages (`loss_wide`, library filter; `loss_wide_shim`, through `tools/udp_shim.py`)

Messages per second at the receiver, median of the repeats that ended; `python3 tools/bench/extras.py runs loss_wide loss_wide_shim`.

| loss | `loss_wide` msg/s (spread; runs) | against 0 % | `loss_wide_shim` msg/s (spread; runs) | cpu ns/msg | datagrams/msg | confirmation B/msg | retransmitted share of bytes |
| --- | --- | --- | --- | --- | --- | --- | --- |
| 0 | 339 411 (5.9 %; 5) | 1.00 | 342 407 (1.3 %; 2; no shim at 0) | 6 574 | 1.063 | 54.0 | 0.72 % |
| 0.001 % | 337 848 (9.6 %; 5) | 1.00 | 323 483 (0.3 %; 2) | 6 645 | 1.065 | 55.0 | 0.75 % |
| 0.01 % | 301 043 (21.0 %; 5) | 0.89 | 316 246 (0.7 %; 2) | 6 678 | 1.066 | 57.6 | 0.60 % |
| 0.1 % | 222 081 (32.8 %; 5) | 0.65 | 260 262 (5.6 %; 2) | 6 780 | 1.066 | 60.6 | 0.43 % |
| 0.5 % | 140 825 (16.9 %; 5) | 0.41 | 145 020 (19.3 %; 2) | 7 149 | 1.070 | 62.9 | 0.73 % |
| 1 % | 117 481 (14.3 %; 5) | 0.35 | 107 035 (6.6 %; 2) | 7 348 | 1.073 | 65.2 | 1.1 % |
| 5 % | 44 098 (26.7 %; 5) | 0.13 | 40 866 (18.8 %; 2) | 9 034 | 1.088 | 74.3 | 5.5 % |
| 10 % | 16 747 (103 %; 5) | 0.049 | 21 832 (34.2 %; 2) | 11 846 | 1.12 | 80.1 | 11.9 % |
| 25 % | 394 (132 %; 4 of 5) | 0.0012 | 610 (44.9 %; 2) | 35 712 | 1.20 | 89.9 | 30.5 % |
| 50, 75, 90 % | no number: the run does not end (F-034) | - | no number (6 of 6) | - | - | - | - |

(the cpu, datagram, confirmation and retransmission columns are `loss_wide`'s; the shim's are in `extras.py`'s output and agree to within the columns' spread.) Against the raw UDP of the same file
(`udp_mmsg`, `udp_raw`): **not run** (F-020).

For the runs that did not end the sender's own counts (`python3 tools/bench/unfinished.py runs loss_wide`; not a goodput): at 50 % 61 232 messages sent in 10 s and 186 still outstanding after its drain,
at 75 % 12 422 and 1 419, at 90 % 5 201 and 3 012; the sender is held at about the 65 536-message span from 25 % on (W-1).

Read as: the curve has a knee. Up to 0.001 % the rate is the loss-free one; from 0.01 % it falls (0.89, 0.65, 0.41, 0.35 at 0.01, 0.1, 0.5, 1 %), 0.13 at 5 %, 0.05 at 10 % and a thousandth at
25 %, and above that the run does not end. The overhead is the confirmation bytes (54 to 90 per message) and the data sent again (0.7 % to 30 % of the bytes), the datagrams per message 1.06 to 1.20.
The spreads of the lossy rows are above the sweep's 25 % limit from 0.1 % (32.8 %, 26.7 %, 103 %, 132 %): the rate depends on which messages the seeded filter hits when, and the
low-loss rows depend on the drops of the kernel's socket buffer already present at 0 % (the library retransmits 0.7 % of the bytes without any loss, S3). The two methods agree
(filter against shim, 2 repeats of the shim, mains power): 0.91 to 1.17 times (shim over filter) at 0.001 to 5 %, and inside each other's range at 10 and 25 %; with 2 repeats this is an agreement of the shape, not of the numbers. Repeats 3 to 5
of the shim were taken on battery and are not used; to complete the point: `python3 tools/bench/run.py loss_wide_shim --only variant=unoptimized` on mains power in the `performance` profile.

## 2. Mixed sizes under loss (H4)

The primary workload with one 64 MiB (or 256 MiB) transfer on the same responder, from a second sender (`reqresp_mixed_transfer_*`: 0 % loss; `reqresp_mixed_loss`: the same under loss; the requests alone under
loss are section 0). `python3 tools/bench/stalls.py runs reqresp_mixed_transfer_64mib reqresp_mixed_transfer_256mib reqresp_mixed_loss`, `python3 tools/bench/extras.py runs ...`.

| transfer | loss | req/s (spread) | p50 / p99 / p99.9 ms | stalled samples of 100 ms | transfer GB/s | transfer messages in the run |
| --- | --- | --- | --- | --- | --- | --- |
| none | 0 | 28 473 (0.8 %) | 2.62 / 2.88 / 3.41 | 0 | - | - |
| 64 MiB | 0 | 25 136 (5.9 %) | 2.36 / 33.6 / 37.7 | 0 | 0.396 | 60 |
| 64 MiB | 0.1 % | 24 505 (4.2 %) | 2.36 / 4.72 / 218 | 0 | 0.208 | 32 |
| 64 MiB | 1 % | 10 934 (2.4 %) | 2.36 / 218 / 218 | 0 | 0.107 | 17 |
| 64 MiB | 5 % | 2 758 (3.1 %) | 1.18 / 218 / 604 | 0 | 0.040 | 7 |
| none | 0 (256 MiB reference run) | 28 449 (1.2 %) | 2.62 / 2.88 / 3.15 | 0 | - | - |
| 256 MiB | 0 | 20 078 (6.1 %; 3 of 5 runs) | 2.36 / 5.24 / 205 | 7.6 % | 0.612 | 24 |

Observation (H4: no blocking between messages improves the tail; supported for the library, partly, orientation only):

* **Between messages the library does not block.** At 0.1 and 1 % loss the median round trip stays at 2.36 ms, with or without a 64 MiB transfer on the same responder, while the 99th percentile is the
  fixed timeout: a message that lost a datagram waits for its own 200 ms, the 63 other open requests complete at their normal time. Requests alone and requests with the transfer give the
  same rate and the same percentiles at 1 % (10 896 and 10 934 requests/s; 218 ms each) and at 5 % (2 677 and 2 758). That is the absence of head-of-line blocking between messages that H4 names, on the library's side.
* **What the timeout does to the tail is the same with or without the large message**: p99 is 218 ms at 1 %, p99.9 604 ms at 5 %. The fixed 200 ms (W-2) sets the tail, not the transfer.
* **Where a large message does cost the small ones, without loss** (W-3): the 64 MiB transfer takes 0.40 GB/s, the requests keep 0.88 of their rate (25.1 thousand against 28.5), p50 is unchanged and p99 is
  33.6 ms against 2.9 (p99.9 37.7 against 3.4): all blocks of a started message go before any later message. At 256 MiB the transfer takes 0.61 GB/s, 7.6 % of the 100 ms samples of the run carry no completed
  request, p99 5.2 and p99.9 205 ms, the rate is 0.71 of the loss-free one (3 runs: see above). Under loss the transfer's own rate falls (0.40, 0.21, 0.11, 0.04 GB/s at 0, 0.1, 1, 5 %): its 16 384 blocks of 4 KiB meet the same filter.
* **Against TCP: not tested.** H4 is a comparison with a stream transport's head-of-line blocking; framed TCP under the same loss needs `tc netem` (not run: above). The library's side is shown; the improvement over TCP is not measured here.

## 3. Framed TCP under the same loss, and where MDP and TCP cross: not tested

`tcp_framed` and iperf2 take their loss from `tc netem` (a TCP connection cannot be dropped from userspace; the shim forwards UDP only). The rows (`reqresp_loss_netns`, `loss_wide_netns`, `reqresp_rtt`,
`reqresp_heterogeneous`) are **not run (environment not confirmed)**; the commands are in section 0. The loss and round trip time at which MDP and TCP cross is therefore **not known**. For the reference the loss-free
ratios are S3's (library over `tcp_framed` at 64 open: 0.20 in the 9000 form; 0.69 to 0.77 for one-way small messages), and the library's curve above is what the TCP curve will be set beside.

## 4. What the data says (orientation only)

* **Primary workload.** 0.87, 0.38 and 0.094 of the loss-free rate at 0.1, 1 and 5 % loss (28.6, 24.8, 10.9, 2.7 thousand requests/s), median round trip untouched, 99th percentile one fixed timeout (218 ms), 99.9th two at 5 %. One lost
  datagram holds a request slot for 200 ms at any loss: the curve is the fixed timeout (W-2) times the share of requests hit. Burst length does not matter at a given mean up to 16 datagrams; bursts of 64 stop the loop for 304 ms (W-1).
* **One-way.** Flat to 0.001 %, 0.65 of the loss-free rate at 0.1 %, 0.35 at 1 %, 0.13 at 5 %, 0.05 at 10 %, 0.001 at 25 %; at 50 % and above the run does not end (F-034). Overhead: 0.7 to 30 % of the bytes sent again, 54 to 90 confirmation bytes per message, 1.06 to 1.20 datagrams.
* **H4** supported for the library alone (no blocking between messages: median unchanged, a lost message delays only itself; with a 64 MiB transfer p99 is 11.7 times at 0 % loss), **not tested** against TCP.
* **Where MDP's fixed timeout dominates**: every lossy row above. The 200 ms does not scale with the round trip (not run), so on a path with a round trip of 50 ms it would be 4 round trips; that is the row `reqresp_rtt` will show.
* **Crossover with TCP, RTT curves, loss by RTT**: not tested (environment not confirmed).

## 5. Not run, and found

| row | why | command, after the owner's cycle |
| --- | --- | --- |
| every row with a round trip time (`reqresp_rtt`), loss for `tcp_framed` (`reqresp_loss_netns`, `loss_wide_netns`), heterogeneous paths | not run (environment not confirmed): needs `tc netem` on a veth pair | section 0 |
| Gilbert-Elliott burst loss | no substitute without netem: the scripted drops above are deterministic bursts | `python3 tools/bench/run.py reqresp_loss_netns` (burst rows of `tools/env/netem.sh`) |
| raw UDP (`udp_mmsg`, `udp_raw`) through the shim | F-020 | `tools/witnesses/F-020/run.sh` |
| `loss_wide_shim`, repeats 3 to 5 | taken on battery, not used | `python3 tools/bench/run.py loss_wide_shim --only variant=unoptimized`, then the report command |
| `reqresp_mixed_transfer_256mib`, 2 runs | excluded by the runner's placement check (the transfer's process outside the CPU set) | delete the two run folders under `runs/reqresp_mixed_transfer_256mib/` named in `results/reqresp_mixed_transfer_256mib.md`, run the sweep again |
| completion time of a message as a distribution; Gilbert chain; loss by RTT grid | the run record has none; no netem; no sweep | not tested |

Filed: **F-034** (the one-way run does not end at 50 % loss and above, one in five at 25 %; `tools/witnesses/F-034`). **F-035** (found by the stage's gate, not by a measurement: the library's test `stop_sequence` fails about once in 50 runs under ASan/UBSan; the first gate run failed on it, the second passed; `tools/witnesses/F-035`). Seen again: the retransmissions at 0 % loss of the one-way point (S3, F-031's neighbourhood: the kernel's socket buffer),
F-020 (raw UDP through the shim). The two tools added (`stalls.py`, `unfinished.py`) and the sweep file are held by `tests/bench/test_loss_tools.py`.

## For the next stage

* The library's rate under loss at 64 open is set by the 200 ms: a load curve (S5) taken with loss would read the timeout, not the data path. The open-loop rows of S5 are at 0 % loss.
* The sender is held at about 65 536 messages in flight at 25 % loss and above (F-034, W-1): S7's burst and outage rows meet the same limit.
