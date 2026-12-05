# Class `reqresp`

Sweeps of this class only: a class has its own primary metric (`messages_per_s`) and its own axes; the classes `reqresp`, `iops` and `bulk` never share a table cell or an axis.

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
| commit | 5ad1091fd181 |
| runs | 130 |

## reqresp_outstanding_mtu1500

Parameter `outstanding`; median of `messages_per_s` with the spread (range / median) in brackets; `*` marks a point with orientation-only runs; `-` no numbers. Full page: [reqresp_outstanding_mtu1500.md](reqresp_outstanding_mtu1500.md).

| outstanding | unoptimized |
| --- | --- |
| 1 | 704.9 (2.0%)* |
| 2 | 1351 (2.4%)* |
| 4 | 2572 (2.9%)* |
| 8 | 4694 (2.3%)* |
| 16 | 8820 (2.2%)* |
| 32 | 16420 (2.7%)* |
| 64 | 30821 (2.6%)* |
| 128 | 65730 (4.0%)* |
| 256 | 77460 (2.9%)* |
| 512 | 92315 (4.1%)* |
| 1024 | 96603 (3.8%)* |
| 2048 | 90913 (4.7%)* |
| 4096 | 69732 (10.5%)* |

## reqresp_outstanding_mtu9000

Parameter `outstanding`; median of `messages_per_s` with the spread (range / median) in brackets; `*` marks a point with orientation-only runs; `-` no numbers. Full page: [reqresp_outstanding_mtu9000.md](reqresp_outstanding_mtu9000.md).

| outstanding | unoptimized |
| --- | --- |
| 1 | 743.4 (2.3%)* |
| 2 | 1408 (2.2%)* |
| 4 | 2658 (4.1%)* |
| 8 | 4876 (2.8%)* |
| 16 | 8716 (2.1%)* |
| 32 | 15906 (1.9%)* |
| 64 | 28810 (2.3%)* |
| 128 | 55044 (2.5%)* |
| 256 | 94446 (2.4%)* |
| 512 | 129177 (2.8%)* |
| 1024 | 142688 (3.0%)* |
| 2048 | 143077 (2.7%)* |
| 4096 | 141768 (3.9%)* |
