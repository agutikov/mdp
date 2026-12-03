# reqresp_write_outstanding

Class `reqresp`; sweep file `tools/bench/sweeps/reqresp_write_outstanding.toml`; varied parameter `outstanding`; primary metric `messages_per_s` (msg/s).

Mode: orientation numbers included (`--orientation`). Runs: 65 in the numbers, 0 excluded, 0 not run, 0 damaged.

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
| commit | c473e7a49c9a |
| runs | 65 |

## Points

One row per variant and value: the median of the repeats that count, their smallest and largest, the interquartile range, and the spread by the sweep's own statistic (range / median, limit 10 %). A point with no eligible run has no numbers.

| value | variant | status | runs used / read | median | min .. max | IQR (q1 .. q3) | spread | rtt p50 us | rtt p99 us | rtt p99.9 us | cpu ns per request | commit |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| 1 | unoptimized | orientation only | 5 / 5 | 778.0 | 770.4 .. 785.1 | 774.0 .. 782.7 | 1.9% | 1180 | 2359 | 2359 | 205678 | c473e7a49c9a |
| 2 | unoptimized | orientation only | 5 / 5 | 1504 | 1462 .. 1513 | 1488 .. 1512 | 3.4% | 1180 | 2359 | 2359 | 130204 | c473e7a49c9a |
| 4 | unoptimized | orientation only | 5 / 5 | 2868 | 2771 .. 2873 | 2821 .. 2872 | 3.6% | 1180 | 2359 | 2621 | 91046 | c473e7a49c9a |
| 8 | unoptimized | orientation only | 5 / 5 | 5233 | 5153 .. 5329 | 5207 .. 5305 | 3.4% | 1311 | 2621 | 2621 | 62972 | c473e7a49c9a |
| 16 | unoptimized | orientation only | 5 / 5 | 9256 | 9211 .. 9501 | 9213 .. 9364 | 3.1% | 1442 | 2621 | 2884 | 44996 | c473e7a49c9a |
| 32 | unoptimized | orientation only | 5 / 5 | 16693 | 16581 .. 16861 | 16629 .. 16732 | 1.7% | 2359 | 2884 | 3105 | 30914 | c473e7a49c9a |
| 64 | unoptimized | orientation only | 5 / 5 | 29992 | 29614 .. 30178 | 29743 .. 30007 | 1.9% | 2359 | 3146 | 3408 | 23723 | c473e7a49c9a |
| 128 | unoptimized | orientation only | 5 / 5 | 61118 | 59423 .. 62255 | 60941 .. 61691 | 4.6% | 2359 | 3146 | 3408 | 17911 | c473e7a49c9a |
| 256 | unoptimized | orientation only | 5 / 5 | 99097 | 98397 .. 99311 | 98698 .. 99284 | 0.9% | 2621 | 3408 | 3932 | 15750 | c473e7a49c9a |
| 512 | unoptimized | orientation only | 5 / 5 | 146799 | 146780 .. 147410 | 146799 .. 147041 | 0.4% | 2884 | 4719 | 5243 | 14969 | c473e7a49c9a |
| 1024 | unoptimized | orientation only | 5 / 5 | 178547 | 178059 .. 179349 | 178537 .. 178947 | 0.7% | 3932 | 6816 | 8389 | 14758 | c473e7a49c9a |
| 2048 | unoptimized | orientation only | 5 / 5 | 182963 | 181194 .. 183533 | 182648 .. 183186 | 1.3% | 4719 | 10486 | 14680 | 14810 | c473e7a49c9a |
| 4096 | unoptimized | orientation only | 5 / 5 | 182519 | 181928 .. 182857 | 182086 .. 182824 | 0.5% | 4719 | 13631 | 18874 | 14831 | c473e7a49c9a |

Median, min, max and IQR are of `messages_per_s`. Every column is in `reqresp_write_outstanding.csv`.

## Comparison with the reference variant

No variant has numbers beside a reference at the same value.

## Runs not in the numbers

None: every run read is in the numbers.

## Plots

![reqresp_write_outstanding throughput](plots/reqresp_write_outstanding.throughput.svg)

Source: `plots/reqresp_write_outstanding.throughput.plot.json`.

![reqresp_write_outstanding latency](plots/reqresp_write_outstanding.latency.svg)

Source: `plots/reqresp_write_outstanding.latency.plot.json`.

![reqresp_write_outstanding cpu](plots/reqresp_write_outstanding.cpu.svg)

Source: `plots/reqresp_write_outstanding.cpu.plot.json`.
