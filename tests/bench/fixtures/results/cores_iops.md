# cores_iops

Class `iops`; sweep file `tools/bench/sweeps/cores_iops.toml`; varied parameter `cores`; primary metric `messages_per_s` (msg/s).

Mode: orientation numbers included (`--orientation`). Runs: 12 in the numbers, 12 excluded, 0 not run, 0 damaged.

## Environment fingerprint

What the runs in the numbers ran on.

| field | value |
| --- | --- |
| kernel | 6.0.0-fixture |
| cpu | Synthetic CPU, 8 logical |
| governor | performance x8 |
| power | profile performance, mains on |
| build | release O3 |
| interfaces | lo mtu 65536 |
| label | synthetic fixture record: not a measurement |
| commit | 0123456789ab |
| runs | 12 |

## Points

One row per variant and value: the median of the repeats that count, their smallest and largest, the interquartile range, and the spread by the sweep's own statistic (range / median, limit 10 %). A point with no eligible run has no numbers.

| value | variant | status | runs used / read | median | min .. max | IQR (q1 .. q3) | spread | rtt p50 us | rtt p99 us | rtt p99.9 us | cpu ns per message | commit |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| 1 | original | no numbers | 0 / 3 | - | - | - | - | - | - | - | - | - |
| 2 | original | no numbers | 0 / 3 | - | - | - | - | - | - | - | - | - |
| 4 | original | no numbers | 0 / 3 | - | - | - | - | - | - | - | - | - |
| unrestricted | original | no numbers | 0 / 3 | - | - | - | - | - | - | - | - | - |
| 1 | unoptimized | result | 3 / 3 | 254778 | 245564 .. 256287 | 250171 .. 255532 | 4.2% | - | - | - | 10000 | 0123456789ab |
| 2 | unoptimized | result | 3 / 3 | 436784 | 435300 .. 450195 | 436042 .. 443490 | 3.4% | - | - | - | 5556 | 0123456789ab |
| 4 | unoptimized | result | 3 / 3 | 778514 | 772189 .. 804510 | 775352 .. 791512 | 4.2% | - | - | - | 3226 | 0123456789ab |
| unrestricted | unoptimized | result | 3 / 3 | 840708 | 830167 .. 861707 | 835438 .. 851207 | 3.8% | - | - | - | 2941 | 0123456789ab |

Median, min, max and IQR are of `messages_per_s`. Every column is in `cores_iops.csv`.

## Comparison with the reference variant

No variant has numbers beside a reference at the same value.

## Runs not in the numbers

Listed, never hidden, never in a median.

| run | kind | reasons |
| --- | --- | --- |
| original.cores=1.r1.a5f217c905 | excluded | no_verdicts: the original has no summary or verdicts: packets per second only; collector_missing: no collectors are attached to the original |
| original.cores=1.r2.fd8356efae | excluded | no_verdicts: the original has no summary or verdicts: packets per second only; collector_missing: no collectors are attached to the original |
| original.cores=1.r3.c3cd67384c | excluded | no_verdicts: the original has no summary or verdicts: packets per second only; collector_missing: no collectors are attached to the original |
| original.cores=2.r1.de3cdf901d | excluded | no_verdicts: the original has no summary or verdicts: packets per second only; collector_missing: no collectors are attached to the original |
| original.cores=2.r2.fbfdc6a646 | excluded | no_verdicts: the original has no summary or verdicts: packets per second only; collector_missing: no collectors are attached to the original |
| original.cores=2.r3.9d1e86cb40 | excluded | no_verdicts: the original has no summary or verdicts: packets per second only; collector_missing: no collectors are attached to the original |
| original.cores=4.r1.51d27514ec | excluded | no_verdicts: the original has no summary or verdicts: packets per second only; collector_missing: no collectors are attached to the original |
| original.cores=4.r2.e2aed4b759 | excluded | no_verdicts: the original has no summary or verdicts: packets per second only; collector_missing: no collectors are attached to the original |
| original.cores=4.r3.d69e333ca0 | excluded | no_verdicts: the original has no summary or verdicts: packets per second only; collector_missing: no collectors are attached to the original |
| original.cores=unrestricted.r1.98c0f5ce26 | excluded | no_verdicts: the original has no summary or verdicts: packets per second only; collector_missing: no collectors are attached to the original |
| original.cores=unrestricted.r2.03986721d3 | excluded | no_verdicts: the original has no summary or verdicts: packets per second only; collector_missing: no collectors are attached to the original |
| original.cores=unrestricted.r3.29a937f12d | excluded | no_verdicts: the original has no summary or verdicts: packets per second only; collector_missing: no collectors are attached to the original |

## Plots

![cores_iops throughput](plots/cores_iops.throughput.svg)

Source: `plots/cores_iops.throughput.plot.json`.

![cores_iops cpu](plots/cores_iops.cpu.svg)

Source: `plots/cores_iops.cpu.plot.json`.
