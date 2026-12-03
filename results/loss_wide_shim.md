# loss_wide_shim

Class `iops`; sweep file `tools/bench/sweeps/loss_wide_shim.toml`; varied parameter `loss`; primary metric `messages_per_s` (msg/s).

Mode: orientation numbers included (`--orientation`). Runs: 18 in the numbers, 0 excluded, 6 not run, 0 damaged.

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
| runs | 18 |

## Points

One row per variant and value: the median of the repeats that count, their smallest and largest, the interquartile range, and the spread by the sweep's own statistic (range / median, limit 25 %). A point with no eligible run has no numbers.

| value | variant | status | runs used / read | median | min .. max | IQR (q1 .. q3) | spread | rtt p50 us | rtt p99 us | rtt p99.9 us | cpu ns per message | commit |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| 0 | unoptimized | orientation only | 2 / 2 | 342407 | 340121 .. 344694 | 341264 .. 343551 | 1.3% | - | - | - | 6582 | a0411596e25e |
| 0.001 | unoptimized | orientation only | 2 / 2 | 323483 | 323021 .. 323945 | 323252 .. 323714 | 0.3% | - | - | - | 6269 | a0411596e25e |
| 0.01 | unoptimized | orientation only | 2 / 2 | 316246 | 315179 .. 317313 | 315712 .. 316779 | 0.7% | - | - | - | 6465 | a0411596e25e |
| 0.1 | unoptimized | orientation only | 2 / 2 | 260262 | 252936 .. 267588 | 256599 .. 263925 | 5.6% | - | - | - | 6662 | a0411596e25e |
| 0.5 | unoptimized | orientation only | 2 / 2 | 145020 | 131018 .. 159021 | 138019 .. 152020 | 19.3% | - | - | - | 7191 | a0411596e25e |
| 1 | unoptimized | orientation only | 2 / 2 | 107035 | 103480 .. 110591 | 105258 .. 108813 | 6.6% | - | - | - | 7661 | a0411596e25e |
| 5 | unoptimized | orientation only | 2 / 2 | 40866 | 37035 .. 44698 | 38951 .. 42782 | 18.8% | - | - | - | 9562 | a0411596e25e |
| 10 | unoptimized | orientation only | 2 / 2 | 21832 | 18093 .. 25570 | 19962 .. 23701 | 34.2% | - | - | - | 12442 | a0411596e25e |
| 25 | unoptimized | orientation only | 2 / 2 | 609.9 | 473.0 .. 746.8 | 541.4 .. 678.3 | 44.9% | - | - | - | 31122 | a0411596e25e |

Median, min, max and IQR are of `messages_per_s`. Every column is in `loss_wide_shim.csv`.

## Comparison with the reference variant

No variant has numbers beside a reference at the same value.

## Runs not in the numbers

Listed, never hidden, never in a median.

| run | kind | reasons |
| --- | --- | --- |
| unoptimized.loss=50.0.r1.563d929ae1 | not run | failed: timeout after 70 s (duration, drain and grace): still running: resp |
| unoptimized.loss=50.0.r2.cd091c3407 | not run | failed: timeout after 70 s (duration, drain and grace): still running: resp |
| unoptimized.loss=75.0.r1.44315045dd | not run | failed: timeout after 70 s (duration, drain and grace): still running: resp |
| unoptimized.loss=75.0.r2.6fd49fe862 | not run | failed: timeout after 70 s (duration, drain and grace): still running: resp |
| unoptimized.loss=90.0.r1.6f5a980561 | not run | failed: timeout after 70 s (duration, drain and grace): still running: resp |
| unoptimized.loss=90.0.r2.39c6584ea9 | not run | failed: timeout after 70 s (duration, drain and grace): still running: resp |

## Plots

![loss_wide_shim throughput](plots/loss_wide_shim.throughput.svg)

Source: `plots/loss_wide_shim.throughput.plot.json`.

![loss_wide_shim cpu](plots/loss_wide_shim.cpu.svg)

Source: `plots/loss_wide_shim.cpu.plot.json`.

![loss_wide_shim loss](plots/loss_wide_shim.loss.svg)

Source: `plots/loss_wide_shim.loss.plot.json`.
