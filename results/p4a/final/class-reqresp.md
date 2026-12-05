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
| commit | 8f5e0745f915 |
| runs | 130 |

## reqresp_outstanding_mtu1500

Parameter `outstanding`; median of `messages_per_s` with the spread (range / median) in brackets; `*` marks a point with orientation-only runs; `-` no numbers. Full page: [reqresp_outstanding_mtu1500.md](reqresp_outstanding_mtu1500.md).

| outstanding | unoptimized |
| --- | --- |
| 1 | 702.5 (2.7%)* |
| 2 | 1351 (3.5%)* |
| 4 | 2544 (2.5%)* |
| 8 | 4699 (3.5%)* |
| 16 | 8808 (1.9%)* |
| 32 | 16353 (3.2%)* |
| 64 | 31156 (4.1%)* |
| 128 | 64617 (4.5%)* |
| 256 | 77375 (3.0%)* |
| 512 | 91815 (4.0%)* |
| 1024 | 94611 (4.7%)* |
| 2048 | 90226 (13.1%)* |
| 4096 | 69103 (22.4%)* |

## reqresp_outstanding_mtu9000

Parameter `outstanding`; median of `messages_per_s` with the spread (range / median) in brackets; `*` marks a point with orientation-only runs; `-` no numbers. Full page: [reqresp_outstanding_mtu9000.md](reqresp_outstanding_mtu9000.md).

| outstanding | unoptimized |
| --- | --- |
| 1 | 743.2 (3.0%)* |
| 2 | 1409 (3.6%)* |
| 4 | 2649 (3.3%)* |
| 8 | 4786 (4.8%)* |
| 16 | 8655 (1.7%)* |
| 32 | 15883 (2.0%)* |
| 64 | 28571 (1.5%)* |
| 128 | 55216 (1.7%)* |
| 256 | 94487 (1.0%)* |
| 512 | 128949 (3.7%)* |
| 1024 | 142913 (3.4%)* |
| 2048 | 142405 (2.8%)* |
| 4096 | 141781 (2.7%)* |
