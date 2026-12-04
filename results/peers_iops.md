# peers_iops

Class `iops`; sweep file `tools/bench/sweeps/peers_iops.toml`; varied parameter `peers`; primary metric `messages_per_s` (msg/s).

Mode: orientation numbers included (`--orientation`). Runs: 71 in the numbers, 5 excluded, 9 not run, 0 damaged.

> **ORIENTATION ONLY: at least one run in the numbers below was taken off mains power or outside the performance profile, or with the --quick override. These are not results.**

## Environment fingerprint

What the runs in the numbers ran on.

| field | value |
| --- | --- |
| kernel | 7.3.4-3-MANJARO |
| cpu | Intel(R) Core(TM) i9-14900HX, 32 logical |
| governor | powersave x32 |
| power | profile balanced, mains on |
| build | release O3 |
| interfaces | lo mtu 65536 |
| label | orientation only: profile=balanced, ac=True, governor=powersave |
| commit | 484319daabbc |
| runs | 71 |

## Points

One row per variant and value: the median of the repeats that count, their smallest and largest, the interquartile range, and the spread by the sweep's own statistic (range / median, limit 15 %). A point with no eligible run has no numbers.

| value | variant | status | runs used / read | median | min .. max | IQR (q1 .. q3) | spread | rtt p50 us | rtt p99 us | rtt p99.9 us | cpu ns per message | commit |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| 1 | tcp_framed | orientation only | 5 / 5 | 326887 | 319134 .. 335285 | 323516 .. 333493 | 4.9% | - | - | - | 4535 | 484319daabbc |
| 2 | tcp_framed | orientation only | 5 / 5 | 794979 | 782050 .. 1192443 | 787743 .. 1065352 | 51.6% | - | - | - | 2932 | 484319daabbc |
| 4 | tcp_framed | orientation only | 5 / 5 | 1278652 | 1267263 .. 1296261 | 1273106 .. 1279121 | 2.3% | - | - | - | 1966 | 484319daabbc |
| 8 | tcp_framed | orientation only | 5 / 5 | 1259483 | 1249236 .. 1269341 | 1252583 .. 1262440 | 1.6% | - | - | - | 2036 | 484319daabbc |
| 16 | tcp_framed | orientation only | 5 / 5 | 1266169 | 1264443 .. 1272844 | 1265596 .. 1269752 | 0.7% | - | - | - | 2043 | 484319daabbc |
| 32 | tcp_framed | orientation only | 5 / 5 | 1309724 | 1296217 .. 1315516 | 1303719 .. 1312944 | 1.5% | - | - | - | 2099 | 484319daabbc |
| 64 | tcp_framed | orientation only | 3 / 5 | 1627764 | 1572646 .. 1764753 | 1600205 .. 1696259 | 11.8% | - | - | - | 2156 | 484319daabbc |
| 1 | udp_mmsg | orientation only | 5 / 5 | 493033 | 485628 .. 496157 | 492939 .. 493845 | 2.1% | - | - | - | 2929 | 484319daabbc |
| 2 | udp_mmsg | orientation only | 4 / 4 | 970944 | 956256 .. 975020 | 965518 .. 973716 | 1.9% | - | - | - | 2644 | 484319daabbc |
| 1 | unoptimized | orientation only | 4 / 5 | 247421 | 239925 .. 250738 | 244432 .. 249364 | 4.4% | - | - | - | 10178 | 484319daabbc |
| 2 | unoptimized | orientation only | 4 / 5 | 233186 | 224960 .. 241314 | 226883 .. 239465 | 7.0% | - | - | - | 10808 | 484319daabbc |
| 4 | unoptimized | orientation only | 5 / 5 | 299582 | 235794 .. 337850 | 250000 .. 314399 | 34.1% | - | - | - | 10578 | 484319daabbc |
| 8 | unoptimized | orientation only | 5 / 5 | 320842 | 291314 .. 328732 | 304073 .. 321200 | 11.7% | - | - | - | 11103 | 484319daabbc |
| 16 | unoptimized | orientation only | 5 / 5 | 289851 | 260947 .. 299997 | 282320 .. 294113 | 13.5% | - | - | - | 12537 | 484319daabbc |
| 32 | unoptimized | orientation only | 5 / 5 | 252868 | 221207 .. 255483 | 250500 .. 254537 | 13.6% | - | - | - | 14816 | 484319daabbc |
| 64 | unoptimized | orientation only | 1 / 2 | 299755 | 299755 .. 299755 | 299755 .. 299755 | - | - | - | - | 19546 | 484319daabbc |

Median, min, max and IQR are of `messages_per_s`. Every column is in `peers_iops.csv`.

## Comparison with the reference variant

Ratio of the medians of `messages_per_s` against `unoptimized` at the same value. A ratio within the measured noise bound of 1 is printed as "within noise": 6 % for class `iops`, or the larger bound of a point that `noise.json` lists as noisier than its class (the column `bound`). The bound was taken: orientation only: AC on, platform_profile performance, governor powersave (intel_pstate active, energy_performance_preference performance, no_turbo 0) on the run's CPUs 2,4,6,8; msgsize_iops and msgsize_bulk at build a1763310baf1, cores_iops and reqresp_cores at 382614a (runner and validation fixes of this stage; the library and the baselines are the same sources).

| value | variant | against | ratio | bound | spread (variant) | spread (reference) | verdict |
| --- | --- | --- | --- | --- | --- | --- | --- |
| 1 | tcp_framed | unoptimized | 1.321 | 6 % | 4.9% | 4.4% | higher (orientation only) |
| 2 | tcp_framed | unoptimized | 3.409 | 6 % | 51.6% | 7.0% | higher (orientation only) |
| 4 | tcp_framed | unoptimized | 4.268 | 6 % | 2.3% | 34.1% | higher (orientation only) |
| 8 | tcp_framed | unoptimized | 3.926 | 6 % | 1.6% | 11.7% | higher (orientation only) |
| 16 | tcp_framed | unoptimized | 4.368 | 6 % | 0.7% | 13.5% | higher (orientation only) |
| 32 | tcp_framed | unoptimized | 5.179 | 6 % | 1.5% | 13.6% | higher (orientation only) |
| 64 | tcp_framed | unoptimized | 5.430 | 6 % | 11.8% | - | higher (orientation only) |
| 1 | udp_mmsg | unoptimized | 1.993 | 6 % | 2.1% | 4.4% | higher (orientation only) |
| 2 | udp_mmsg | unoptimized | 4.164 | 6 % | 1.9% | 7.0% | higher (orientation only) |

## Runs not in the numbers

Listed, never hidden, never in a median.

| run | kind | reasons |
| --- | --- | --- |
| tcp_framed.peers=64.r2.8c595b9b0a | excluded | collector_missing: req18: stability unavailable (t_ms does not increase: no variance is claimed) |
| tcp_framed.peers=64.r4.8db651b3c6 | excluded | collector_missing: req25: stability unavailable (t_ms does not increase: no variance is claimed) |
| udp_mmsg.peers=16.r1.e6d9fe77ca | not run | failed: timeout after 70 s (duration, drain and grace): still running: resp |
| udp_mmsg.peers=2.r2.1ef0a337cf | not run | failed: timeout after 70 s (duration, drain and grace): still running: resp |
| udp_mmsg.peers=32.r1.70440d7d54 | not run | failed: timeout after 70 s (duration, drain and grace): still running: resp |
| udp_mmsg.peers=4.r1.95f8a3cd5e | not run | failed: timeout after 70 s (duration, drain and grace): still running: resp |
| udp_mmsg.peers=64.r1.83a06122ec | not run | failed: timeout after 70 s (duration, drain and grace): still running: resp |
| udp_mmsg.peers=8.r1.6e124724ed | not run | failed: timeout after 70 s (duration, drain and grace): still running: resp |
| unoptimized.peers=1.r4.72bca16ac2 | excluded | verdict_failed: bounded_memory |
| unoptimized.peers=2.r1.0c66c3daa8 | excluded | noisy_neighbour: other work used 22% of the run's CPUs before the start (limit 20%) |
| unoptimized.peers=64.r1.839541761e | not run | failed: the run record cannot be built: the verdicts of the run disagree with the rules or the summaries: req58.verdicts.json: summary req58.json: the series reads 15990784 bytes resident, the collectors' peak is 15659008; req60.verdicts.json: summary req60.json: the series reads 17199104 bytes resident, the collectors' peak is 16326656 |
| unoptimized.peers=64.r2.59e5c84c4a | excluded | verdict_failed: bounded_memory |
| unoptimized.peers=64.r4.a34e64b4ee | not run | failed: the run record cannot be built: the verdicts of the run disagree with the rules or the summaries: req57.verdicts.json: summary req57.json: the series reads 16203776 bytes resident, the collectors' peak is 15147008; req62.verdicts.json: summary req62.json: the series reads 16052224 bytes resident, the collectors' peak is 15462400; req63.verdicts.json: summary req63.json: the series reads 17412096 bytes resident, the collectors' peak is 16277504 |
| unoptimized.peers=64.r5.7769745cf4 | not run | failed: the run record cannot be built: the verdicts of the run disagree with the rules or the summaries: req56.verdicts.json: summary req56.json: the series reads 15233024 bytes resident, the collectors' peak is 14864384 |

## Plots

![peers_iops throughput](plots/peers_iops.throughput.svg)

Source: `plots/peers_iops.throughput.plot.json`.

![peers_iops cpu](plots/peers_iops.cpu.svg)

Source: `plots/peers_iops.cpu.plot.json`.
