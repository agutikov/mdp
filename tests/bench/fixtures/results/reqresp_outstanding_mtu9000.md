# reqresp_outstanding_mtu9000

Class `reqresp`; sweep file `tools/bench/sweeps/reqresp_outstanding_mtu9000.toml`; varied parameter `outstanding`; primary metric `messages_per_s` (msg/s).

Mode: orientation numbers included (`--orientation`). Runs: 36 in the numbers, 9 excluded, 2 not run, 0 damaged.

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
| runs | 36 |

## Points

One row per variant and value: the median of the repeats that count, their smallest and largest, the interquartile range, and the spread by the sweep's own statistic (range / median, limit 10 %). A point with no eligible run has no numbers.

| value | variant | status | runs used / read | median | min .. max | IQR (q1 .. q3) | spread | rtt p50 us | rtt p99 us | rtt p99.9 us | cpu ns per request | commit |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| 1 | tcp_framed | result | 5 / 5 | 13381 | 13205 .. 13931 | 13378 .. 13855 | 5.4% | 74.73 | 119.6 | 156.9 | 15452 | 0123456789ab |
| 16 | tcp_framed | result | 4 / 5 | 68773 | 68188 .. 71044 | 68600 .. 69367 | 4.2% | 232.7 | 372.2 | 488.6 | 15318 | 0123456789ab |
| 256 | tcp_framed | result | 5 / 6 | 94411 | 91134 .. 94848 | 91309 .. 94415 | 3.9% | 2712 | 4338 | 5694 | 15749 | 0123456789ab |
| 1 | udp_mmsg | result | 5 / 5 | 14376 | 14068 .. 14822 | 14369 .. 14733 | 5.2% | 69.56 | 111.3 | 146.1 | 15085 | 0123456789ab |
| 16 | udp_mmsg | result | 4 / 5 | 87259 | 85852 .. 88209 | 86657 .. 87747 | 2.7% | 183.4 | 293.4 | 385.1 | 14805 | 0123456789ab |
| 256 | udp_mmsg | no numbers | 0 / 5 | - | - | - | - | - | - | - | - | - |
| 1 | unoptimized | result | 4 / 6 | 1911 | 1891 .. 1969 | 1898 .. 1933 | 4.1% | 523.3 | 837.2 | 1099 | 35843 | 0123456789ab |
| 16 | unoptimized | result | 5 / 5 | 21278 | 20402 .. 21465 | 20665 .. 21347 | 5.0% | 752.0 | 1203 | 1579 | 36188 | 0123456789ab |
| 256 | unoptimized | result | 4 / 5 | 54041 | 52243 .. 55000 | 53472 .. 54401 | 5.1% | 4737 | 7579 | 9948 | 36502 | 0123456789ab |

Median, min, max and IQR are of `messages_per_s`. Every column is in `reqresp_outstanding_mtu9000.csv`.

## Comparison with the reference variant

Ratio of the medians of `messages_per_s` against `unoptimized` at the same value. A ratio within the measured noise bound of 1 is printed as "within noise": 8 % for class `reqresp`, or the larger bound of a point that `noise.json` lists as noisier than its class (the column `bound`). The bound was taken: synthetic fixture: not a measurement.

| value | variant | against | ratio | bound | spread (variant) | spread (reference) | verdict |
| --- | --- | --- | --- | --- | --- | --- | --- |
| 1 | tcp_framed | unoptimized | 7.002 | 700 % | 5.4% | 4.1% | within noise |
| 16 | tcp_framed | unoptimized | 3.232 | 8 % | 4.2% | 5.0% | higher |
| 256 | tcp_framed | unoptimized | 1.747 | 8 % | 3.9% | 5.1% | higher |
| 1 | udp_mmsg | unoptimized | 7.522 | 8 % | 5.2% | 4.1% | higher |
| 16 | udp_mmsg | unoptimized | 4.101 | 8 % | 2.7% | 5.0% | higher |

## Runs not in the numbers

Listed, never hidden, never in a median.

| run | kind | reasons |
| --- | --- | --- |
| tcp_framed.outstanding=16.r4.08f522fa59 | excluded | collector_missing: req: perf unavailable (perf_event_paranoid is 3) |
| tcp_framed.outstanding=256.r6.9714513aaa.failed | not run | failed: the run did not finish: requester exited with status 3 |
| udp_mmsg.outstanding=16.r2.888f312522 | excluded | noisy_neighbour: other work used 35% of the run's CPUs before the start (limit 20%) |
| udp_mmsg.outstanding=256.r1.ba13e048c7 | excluded | environment_changed: tools/env/loopback.sh check: differs after the run |
| udp_mmsg.outstanding=256.r2.1a27945597 | excluded | environment_changed: tools/env/loopback.sh check: differs after the run |
| udp_mmsg.outstanding=256.r3.343567caab | excluded | environment_changed: tools/env/loopback.sh check: differs after the run |
| udp_mmsg.outstanding=256.r4.44d56941b4 | excluded | environment_changed: tools/env/loopback.sh check: differs after the run |
| udp_mmsg.outstanding=256.r5.8e77b46c9f | excluded | environment_changed: tools/env/loopback.sh check: differs after the run |
| unoptimized.outstanding=1.r3.f6d52a5e9b | excluded | verdict_failed: integrity |
| unoptimized.outstanding=1.r6.b59e8bfc69.refused | not run | refused: needs owner environment: tools/env/netns.sh check differs |
| unoptimized.outstanding=256.r5.a5f88902f7 | excluded | dirty_tree: tracked files differ from commit 0123456789ab |

## Plots

![reqresp_outstanding_mtu9000 throughput](plots/reqresp_outstanding_mtu9000.throughput.svg)

Source: `plots/reqresp_outstanding_mtu9000.throughput.plot.json`.

![reqresp_outstanding_mtu9000 latency](plots/reqresp_outstanding_mtu9000.latency.svg)

Source: `plots/reqresp_outstanding_mtu9000.latency.plot.json`.

![reqresp_outstanding_mtu9000 cpu](plots/reqresp_outstanding_mtu9000.cpu.svg)

Source: `plots/reqresp_outstanding_mtu9000.cpu.plot.json`.
