# Class `iops`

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
| runs | 60 |

## cores_iops

Parameter `cores`; median of `messages_per_s` with the spread (range / median) in brackets; `*` marks a point with orientation-only runs; `-` no numbers. Full page: [cores_iops.md](cores_iops.md).

| cores | tcp_framed | udp_mmsg | unoptimized |
| --- | --- | --- | --- |
| 1 | 295552 (1.3%)* | 445200 (2.4%)* | 201562 (1.6%)* |
| 4 | 601187 (2.7%)* | 913482 (1.7%)* | 398173 (3.2%)* |

## msgsize_iops

Parameter `size`; median of `messages_per_s` with the spread (range / median) in brackets; `*` marks a point with orientation-only runs; `-` no numbers. Full page: [msgsize_iops.md](msgsize_iops.md).

| size | tcp_framed | udp_mmsg | unoptimized |
| --- | --- | --- | --- |
| 1KiB | 480917 (2.5%)* | 717642 (3.8%)* | 319034 (2.2%)* |
| 64B | 595404 (3.4%)* | 900907 (2.2%)* | 397181 (2.5%)* |
