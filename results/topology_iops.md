# topology_iops

Class `iops`; sweep file `tools/bench/sweeps/topology_iops.toml`; varied parameter `topology`; primary metric `messages_per_s` (msg/s).

Mode: orientation numbers included (`--orientation`). Runs: 34 in the numbers, 1 excluded, 5 not run, 0 damaged.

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
| runs | 34 |

## Points

One row per variant and value: the median of the repeats that count, their smallest and largest, the interquartile range, and the spread by the sweep's own statistic (range / median, limit 15 %). A point with no eligible run has no numbers.

| value | variant | status | runs used / read | median | min .. max | IQR (q1 .. q3) | spread | rtt p50 us | rtt p99 us | rtt p99.9 us | cpu ns per message | commit |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| 1:1 | tcp_framed | orientation only | 5 / 5 | 333134 | 331011 .. 333822 | 331653 .. 333560 | 0.8% | - | - | - | 4516 | 484319daabbc |
| N:1 | tcp_framed | orientation only | 5 / 5 | 1276667 | 1268873 .. 1281013 | 1276606 .. 1278306 | 1.0% | - | - | - | 1966 | 484319daabbc |
| 1:1 | udp_mmsg | orientation only | 5 / 5 | 487352 | 480513 .. 491757 | 483038 .. 489393 | 2.3% | - | - | - | 2974 | 484319daabbc |
| 1:1 | unoptimized | orientation only | 5 / 5 | 246432 | 239507 .. 259091 | 243217 .. 258164 | 7.9% | - | - | - | 10198 | 484319daabbc |
| 1:N | unoptimized | orientation only | 5 / 5 | 442785 | 435126 .. 444987 | 442243 .. 444176 | 2.2% | - | - | - | 10562 | 484319daabbc |
| N:1 | unoptimized | orientation only | 5 / 5 | 254765 | 180023 .. 311630 | 203286 .. 266263 | 51.7% | - | - | - | 11020 | 484319daabbc |
| N:N | unoptimized | orientation only | 4 / 5 | 894012 | 884625 .. 907036 | 889244 .. 899690 | 2.5% | - | - | - | 7942 | 484319daabbc |

Median, min, max and IQR are of `messages_per_s`. Every column is in `topology_iops.csv`.

## Comparison with the reference variant

Ratio of the medians of `messages_per_s` against `unoptimized` at the same value. A ratio within the measured noise bound of 1 is printed as "within noise": 6 % for class `iops`, or the larger bound of a point that `noise.json` lists as noisier than its class (the column `bound`). The bound was taken: orientation only: AC on, platform_profile performance, governor powersave (intel_pstate active, energy_performance_preference performance, no_turbo 0) on the run's CPUs 2,4,6,8; msgsize_iops and msgsize_bulk at build a1763310baf1, cores_iops and reqresp_cores at 382614a (runner and validation fixes of this stage; the library and the baselines are the same sources).

| value | variant | against | ratio | bound | spread (variant) | spread (reference) | verdict |
| --- | --- | --- | --- | --- | --- | --- | --- |
| 1:1 | tcp_framed | unoptimized | 1.352 | 6 % | 0.8% | 7.9% | higher (orientation only) |
| N:1 | tcp_framed | unoptimized | 5.011 | 6 % | 1.0% | 51.7% | higher (orientation only) |
| 1:1 | udp_mmsg | unoptimized | 1.978 | 6 % | 2.3% | 7.9% | higher (orientation only) |

## Runs not in the numbers

Listed, never hidden, never in a median.

| run | kind | reasons |
| --- | --- | --- |
| udp_mmsg.topology=N_1.r1.9f92b1a41a | not run | failed: timeout after 70 s (duration, drain and grace): still running: resp |
| udp_mmsg.topology=N_1.r2.40d7a2f02a | not run | failed: timeout after 70 s (duration, drain and grace): still running: resp |
| udp_mmsg.topology=N_1.r3.4e17bbe191 | not run | failed: timeout after 70 s (duration, drain and grace): still running: resp |
| udp_mmsg.topology=N_1.r4.f0931b2778 | not run | failed: timeout after 70 s (duration, drain and grace): still running: resp |
| udp_mmsg.topology=N_1.r5.84a64ed948 | not run | failed: timeout after 70 s (duration, drain and grace): still running: resp |
| unoptimized.topology=N_N.r1.5501e06ee1 | excluded | noisy_neighbour: other work used 28% of the run's CPUs before the start (limit 20%) |

## Plots

![topology_iops throughput](plots/topology_iops.throughput.svg)

Source: `plots/topology_iops.throughput.plot.json`.

![topology_iops cpu](plots/topology_iops.cpu.svg)

Source: `plots/topology_iops.cpu.plot.json`.
