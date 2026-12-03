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
| commit | 382614a50500 |
| runs | 75 |

## reqresp_cores

Parameter `cores`; median of `messages_per_s` with the spread (range / median) in brackets; `*` marks a point with orientation-only runs; `-` no numbers. Full page: [reqresp_cores.md](reqresp_cores.md).

| cores | tcp_framed | udp_mmsg | unoptimized |
| --- | --- | --- | --- |
| 1 | 95603 (0.3%)* | 101689 (0.3%)* | 37933 (3.7%)* |
| 2 | 143251 (1.4%)* | 190281 (0.7%)* | 31455 (1.5%)* |
| 4 | 146041 (6.8%)* | 190616 (3.3%)* | 28427 (0.9%)* |
| 8 | 150143 (0.5%)* | 190287 (0.5%)* | 30124 (2.0%)* |
| unrestricted | 150019 (0.5%)* | 190193 (0.8%)* | 30245 (5.0%)* |
