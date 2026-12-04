# Class `reqresp`

Sweeps of this class only: a class has its own primary metric (`messages_per_s`) and its own axes; the classes `reqresp`, `iops` and `bulk` never share a table cell or an axis.

> **ORIENTATION ONLY: at least one run in the numbers below was taken off mains power or outside the performance profile, or with the --quick override. These are not results.**

## Environment fingerprint

What the runs in the numbers ran on.

| field | value |
| --- | --- |
| kernel | 6.0.0-fixture |
| cpu | Synthetic CPU, 8 logical |
| governor | powersave x8 |
| power | profile balanced, mains on |
| build | release O3 |
| interfaces | lo mtu 65536 |
| label | orientation only: profile=balanced, ac=True, governor=powersave |
| commit | 0123456789ab |
| runs | 89 |

## reqresp_cores

Parameter `cores`; median of `messages_per_s` with the spread (range / median) in brackets; `*` marks a point with orientation-only runs; `-` no numbers. Full page: [reqresp_cores.md](reqresp_cores.md).

| cores | tcp_framed | udp_mmsg | unoptimized |
| --- | --- | --- | --- |
| 1 | 28855 (2.5%)* | 39194 (2.6%)* | 48054 (3.2%)* |
| 4 | 86995 (3.7%)* | 116216 (3.3%)* | 143019 (2.8%)* |

## reqresp_outstanding_mtu9000

Parameter `outstanding`; median of `messages_per_s` with the spread (range / median) in brackets; `*` marks a point with orientation-only runs; `-` no numbers. Full page: [reqresp_outstanding_mtu9000.md](reqresp_outstanding_mtu9000.md).

| outstanding | tcp_framed | udp_mmsg | unoptimized |
| --- | --- | --- | --- |
| 1 | 13635 (2.7%)* | 14415 (3.0%)* | 2623 (3.2%)* |
| 16 | 69239 (41.0%)* | 86750 (3.2%)* | 33815 (1.9%)* |
| 64 | 86734 (3.1%)* | 116316 (3.0%)* | 81806 (2.7%)* |
| 256 | 94012 (3.8%)* | 124706 (3.6%)* | 129589 (2.4%)* |
