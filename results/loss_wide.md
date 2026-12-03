# loss_wide

Class `iops`; sweep file `tools/bench/sweeps/loss_wide.toml`; varied parameter `loss`; primary metric `messages_per_s` (msg/s).

Mode: orientation numbers included (`--orientation`). Runs: 44 in the numbers, 0 excluded, 16 not run, 0 damaged.

> **ORIENTATION ONLY: at least one run in the numbers below was taken off mains power or outside the performance profile, or with the --quick override. These are not results.**

## Environment fingerprint

What the runs in the numbers ran on.

| field | value |
| --- | --- |
| kernel | 7.3.4-3-MANJARO |
| cpu | Intel(R) Core(TM) i9-14900HX, 32 logical |
| governor | powersave x32 |
| power | profile performance, mains on |
| build | release O3 |
| interfaces | lo mtu 65536 |
| label | measurement host: AC power, profile=performance, governor=powersave |
| commit | a0411596e25e |
| runs | 44 |

## Points

One row per variant and value: the median of the repeats that count, their smallest and largest, the interquartile range, and the spread by the sweep's own statistic (range / median, limit 25 %). A point with no eligible run has no numbers.

| value | variant | status | runs used / read | median | min .. max | IQR (q1 .. q3) | spread | rtt p50 us | rtt p99 us | rtt p99.9 us | cpu ns per message | commit |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| 0 | unoptimized | orientation only | 5 / 5 | 339411 | 326456 .. 346582 | 336575 .. 342465 | 5.9% | - | - | - | 6574 | a0411596e25e |
| 0.001 | unoptimized | orientation only | 5 / 5 | 337848 | 309134 .. 341582 | 324121 .. 338276 | 9.6% | - | - | - | 6645 | a0411596e25e |
| 0.01 | unoptimized | orientation only | 5 / 5 | 301043 | 240539 .. 303762 | 288029 .. 301709 | 21.0% | - | - | - | 6678 | a0411596e25e |
| 0.1 | unoptimized | orientation only | 5 / 5 | 222081 | 207057 .. 280008 | 211556 .. 263623 | 32.8% | - | - | - | 6780 | a0411596e25e |
| 0.5 | unoptimized | orientation only | 5 / 5 | 140825 | 124514 .. 148449 | 135509 .. 141189 | 17.0% | - | - | - | 7149 | a0411596e25e |
| 1 | unoptimized | orientation only | 5 / 5 | 117481 | 109927 .. 126759 | 110765 .. 118224 | 14.3% | - | - | - | 7348 | a0411596e25e |
| 5 | unoptimized | orientation only | 5 / 5 | 44098 | 35548 .. 47311 | 41968 .. 45196 | 26.7% | - | - | - | 9034 | a0411596e25e |
| 10 | unoptimized | orientation only | 5 / 5 | 16747 | 7112 .. 24445 | 14986 .. 18438 | 103.5% | - | - | - | 11846 | a0411596e25e |
| 25 | unoptimized | orientation only | 4 / 4 | 393.6 | 157.5 .. 677.3 | 208.2 .. 590.9 | 132.1% | - | - | - | 35712 | a0411596e25e |

Median, min, max and IQR are of `messages_per_s`. Every column is in `loss_wide.csv`.

## Comparison with the reference variant

No variant has numbers beside a reference at the same value.

## Runs not in the numbers

Listed, never hidden, never in a median.

| run | kind | reasons |
| --- | --- | --- |
| unoptimized.loss=25.0.r2.d3e9d970d9 | not run | failed: timeout after 70 s (duration, drain and grace): still running: resp |
| unoptimized.loss=50.0.r1.70e0b857f0 | not run | failed: timeout after 70 s (duration, drain and grace): still running: resp |
| unoptimized.loss=50.0.r2.425a60a2c8 | not run | failed: timeout after 70 s (duration, drain and grace): still running: resp |
| unoptimized.loss=50.0.r3.a0d7c24812 | not run | failed: timeout after 70 s (duration, drain and grace): still running: resp |
| unoptimized.loss=50.0.r4.4cc15177fc | not run | failed: timeout after 70 s (duration, drain and grace): still running: resp |
| unoptimized.loss=50.0.r5.9f16a06a8c | not run | failed: timeout after 70 s (duration, drain and grace): still running: resp |
| unoptimized.loss=75.0.r1.da6320c529 | not run | failed: timeout after 70 s (duration, drain and grace): still running: resp |
| unoptimized.loss=75.0.r2.5e4edd163a | not run | failed: timeout after 70 s (duration, drain and grace): still running: resp |
| unoptimized.loss=75.0.r3.52d303ecb7 | not run | failed: timeout after 70 s (duration, drain and grace): still running: resp |
| unoptimized.loss=75.0.r4.2698546ef7 | not run | failed: timeout after 70 s (duration, drain and grace): still running: resp |
| unoptimized.loss=75.0.r5.600d8713ad | not run | failed: timeout after 70 s (duration, drain and grace): still running: resp |
| unoptimized.loss=90.0.r1.7052a7b17d | not run | failed: timeout after 70 s (duration, drain and grace): still running: resp |
| unoptimized.loss=90.0.r2.dcc628e5cd | not run | failed: timeout after 70 s (duration, drain and grace): still running: resp |
| unoptimized.loss=90.0.r3.a4582d1b23 | not run | failed: timeout after 70 s (duration, drain and grace): still running: resp |
| unoptimized.loss=90.0.r4.e640945612 | not run | failed: timeout after 70 s (duration, drain and grace): still running: resp |
| unoptimized.loss=90.0.r5.4517355468 | not run | failed: timeout after 70 s (duration, drain and grace): still running: resp |

## Plots

![loss_wide throughput](plots/loss_wide.throughput.svg)

Source: `plots/loss_wide.throughput.plot.json`.

![loss_wide cpu](plots/loss_wide.cpu.svg)

Source: `plots/loss_wide.cpu.plot.json`.

![loss_wide loss](plots/loss_wide.loss.svg)

Source: `plots/loss_wide.loss.plot.json`.
