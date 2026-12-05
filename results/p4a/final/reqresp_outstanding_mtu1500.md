# reqresp_outstanding_mtu1500

Class `reqresp`; sweep file `tools/bench/sweeps/reqresp_outstanding_mtu1500.toml`; varied parameter `outstanding`; primary metric `messages_per_s` (msg/s).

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
| commit | 8f5e0745f915 |
| runs | 65 |

## Points

One row per variant and value: the median of the repeats that count, their smallest and largest, the interquartile range, and the spread by the sweep's own statistic (range / median, limit 10 %). A point with no eligible run has no numbers.

| value | variant | status | runs used / read | median | min .. max | IQR (q1 .. q3) | spread | rtt p50 us | rtt p99 us | rtt p99.9 us | cpu ns per request | commit |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| 1 | unoptimized | orientation only | 5 / 5 | 702.5 | 694.8 .. 714.1 | 700.1 .. 713.1 | 2.7% | 1180 | 2359 | 2359 | 272116 | 8f5e0745f915 |
| 2 | unoptimized | orientation only | 5 / 5 | 1351 | 1307 .. 1354 | 1316 .. 1351 | 3.5% | 1180 | 2359 | 2621 | 190511 | 8f5e0745f915 |
| 4 | unoptimized | orientation only | 5 / 5 | 2544 | 2520 .. 2583 | 2536 .. 2544 | 2.5% | 1311 | 2621 | 2621 | 126778 | 8f5e0745f915 |
| 8 | unoptimized | orientation only | 5 / 5 | 4699 | 4668 .. 4833 | 4693 .. 4711 | 3.5% | 1442 | 2621 | 2858 | 84199 | 8f5e0745f915 |
| 16 | unoptimized | orientation only | 5 / 5 | 8808 | 8763 .. 8929 | 8790 .. 8847 | 1.9% | 1573 | 2884 | 3146 | 59087 | 8f5e0745f915 |
| 32 | unoptimized | orientation only | 5 / 5 | 16353 | 16114 .. 16632 | 16195 .. 16355 | 3.2% | 2359 | 2884 | 3146 | 45450 | 8f5e0745f915 |
| 64 | unoptimized | orientation only | 5 / 5 | 31156 | 30386 .. 31648 | 31130 .. 31509 | 4.1% | 1835 | 3408 | 3670 | 37061 | 8f5e0745f915 |
| 128 | unoptimized | orientation only | 5 / 5 | 64617 | 63104 .. 65984 | 64577 .. 65809 | 4.5% | 1966 | 3408 | 3932 | 31935 | 8f5e0745f915 |
| 256 | unoptimized | orientation only | 5 / 5 | 77375 | 76567 .. 78871 | 76813 .. 78282 | 3.0% | 3146 | 5243 | 6816 | 31113 | 8f5e0745f915 |
| 512 | unoptimized | orientation only | 5 / 5 | 91815 | 90334 .. 94043 | 91334 .. 93889 | 4.0% | 5243 | 8389 | 10486 | 30863 | 8f5e0745f915 |
| 1024 | unoptimized | orientation only | 5 / 5 | 94611 | 93473 .. 97917 | 94044 .. 96109 | 4.7% | 9437 | 14680 | 18874 | 31226 | 8f5e0745f915 |
| 2048 | unoptimized | orientation only | 5 / 5 | 90226 | 82256 .. 94099 | 90124 .. 90616 | 13.1% | 13631 | 218104 | 234881 | 33290 | 8f5e0745f915 |
| 4096 | unoptimized | orientation only | 5 / 5 | 69103 | 64128 .. 79603 | 68562 .. 73480 | 22.4% | 18874 | 671089 | 939524 | 34632 | 8f5e0745f915 |

Median, min, max and IQR are of `messages_per_s`. Every column is in `reqresp_outstanding_mtu1500.csv`.

## Comparison with the reference variant

No variant has numbers beside a reference at the same value.

## Runs not in the numbers

None: every run read is in the numbers.

## Plots

![reqresp_outstanding_mtu1500 throughput](plots/reqresp_outstanding_mtu1500.throughput.svg)

Source: `plots/reqresp_outstanding_mtu1500.throughput.plot.json`.

![reqresp_outstanding_mtu1500 latency](plots/reqresp_outstanding_mtu1500.latency.svg)

Source: `plots/reqresp_outstanding_mtu1500.latency.plot.json`.

![reqresp_outstanding_mtu1500 cpu](plots/reqresp_outstanding_mtu1500.cpu.svg)

Source: `plots/reqresp_outstanding_mtu1500.cpu.plot.json`.
