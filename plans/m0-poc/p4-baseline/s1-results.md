# P4-S1 results: environment and noise floor

State: **orientation only, profile=performance, governor=powersave** (AC on, energy preference `performance`, turbo on; O-100).
Everything, with the command of each number, is in [results/env.md](../../../results/env.md); the tables are `results/*.md`
(`python3 tools/bench/report.py runs --out results --orientation`; `--check` re-derives them byte for byte from the runs, which are
git-ignored). Build: `tools/bench_build.sh` (release, `build/bench-release`); `msgsize_*` at commit `a1763310baf1`, `cores_iops` and
`reqresp_cores` at `382614a50500`. Sweeps at their own spec, 5 repeats (10 s, bulk 20 s), warm-up 2 s (bulk 4 s), pinned to CPUs 2,4,6,8.
Every row's commit, sweep file, repeats, spread, IQR, fingerprint and eligibility are on the page and in the csv of its sweep
(`results/msgsize_iops.md`, `msgsize_bulk.md`, `cores_iops.md`, `reqresp_cores.md`).

| sweep | runs | used | left out, and why |
| --- | --- | --- | --- |
| `msgsize_iops` | 125 | 74 | 50 iperf2 runs (never eligible: `collector_missing`), 1 library run at 256 B (`noisy_neighbour`) |
| `msgsize_bulk` | 40 | 20 | 10 `udp_mmsg` and library runs at 4 MiB (`verdict_failed: bounded_memory`, F-027), 10 iperf2 runs |
| `cores_iops` | 100 | 75 | 25 iperf2 runs |
| `reqresp_cores` | 75 | 75 | none |

What the data says (orientation only; each figure is a row of `results/env.md`):

* Ceilings on loopback, 4 CPUs: one-way 1 KiB, `udp_mmsg` 0.70 million messages/s, verified framed TCP 0.47, iperf2 UDP 0.61 and TCP 0.67;
  1 MiB messages, iperf2 TCP 15.3 GB/s against 1.82 (`tcp_framed`) and 0.66 GB/s (`udp_mmsg`); 4 KiB request/response with 64 open,
  `udp_mmsg` 0.19 and `tcp_framed` 0.15 million requests/s. The baselines stop growing at 2 CPUs.
* Noise bound per class (`results/noise.json`): `reqresp` 6 %, `iops` 6 %, `bulk` 5 %; a confirming take held at 21 of 21 shared
  points. F-022's point is listed with 9 %. The `bulk` bound rests on 7 points.
* Calibrated 100 % for the offered-load sweeps: `reqresp` library 28.7 thousand, `tcp_framed` 147 thousand, `udp_mmsg` 191 thousand
  requests/s; `iops` library 325 thousand (the seven calibrations differ by 9.8 %), `tcp_framed` 487, `udp_mmsg` 722 thousand messages/s.
* Not run (environment not confirmed, O-067): veth ceilings and everything over netns, netem, socket buffers above 4 MiB.
* Found: F-026, F-028 (fixed), F-027, F-029 (open).
