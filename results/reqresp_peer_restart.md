# reqresp_peer_restart

Class `reqresp`; sweep file `tools/bench/sweeps/reqresp_peer_restart.toml`; varied parameter `peer_restart`; primary metric `messages_per_s` (msg/s).

Mode: orientation numbers included (`--orientation`). Runs: 0 in the numbers, 15 excluded, 0 not run, 0 damaged.

## Environment fingerprint

No run is in the numbers; what the runs read ran on.

| field | value |
| --- | --- |
| kernel | 7.3.4-3-MANJARO |
| cpu | Intel(R) Core(TM) i9-14900HX, 32 logical |
| governor | powersave x32 |
| power | profile balanced, mains on |
| build | release O3 |
| interfaces | lo mtu 65536 |
| label | orientation only: profile=balanced, ac=True, governor=powersave |
| commit | 31f4656352b6 |
| runs | 15 |

## Points

One row per variant and value: the median of the repeats that count, their smallest and largest, the interquartile range, and the spread by the sweep's own statistic (range / median, limit 25 %). A point with no eligible run has no numbers.

| value | variant | status | runs used / read | median | min .. max | IQR (q1 .. q3) | spread | rtt p50 us | rtt p99 us | rtt p99.9 us | cpu ns per request | commit |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| 0.5 | unoptimized | no numbers | 0 / 5 | - | - | - | - | - | - | - | - | - |
| 2 | unoptimized | no numbers | 0 / 5 | - | - | - | - | - | - | - | - | - |
| 10 | unoptimized | no numbers | 0 / 5 | - | - | - | - | - | - | - | - | - |

Median, min, max and IQR are of `messages_per_s`. Every column is in `reqresp_peer_restart.csv`.

## Comparison with the reference variant

No variant has numbers beside a reference at the same value.

## Runs not in the numbers

Listed, never hidden, never in a median.

| run | kind | reasons |
| --- | --- | --- |
| unoptimized.peer_restart=0.5.r1.6e8f6e943b | excluded | verdict_failed: unique_delivery, loss_accounting, eventual_completion |
| unoptimized.peer_restart=0.5.r2.060d89faed | excluded | verdict_failed: unique_delivery, loss_accounting, eventual_completion |
| unoptimized.peer_restart=0.5.r3.55b693f801 | excluded | verdict_failed: unique_delivery, loss_accounting, eventual_completion |
| unoptimized.peer_restart=0.5.r4.caa958c3fb | excluded | verdict_failed: unique_delivery, loss_accounting, eventual_completion |
| unoptimized.peer_restart=0.5.r5.554643634a | excluded | verdict_failed: unique_delivery, loss_accounting, eventual_completion |
| unoptimized.peer_restart=10.0.r1.e116792844 | excluded | verdict_failed: unique_delivery, loss_accounting, eventual_completion |
| unoptimized.peer_restart=10.0.r2.e0bc255fe8 | excluded | verdict_failed: unique_delivery, loss_accounting, eventual_completion |
| unoptimized.peer_restart=10.0.r3.27b5f3d3c2 | excluded | verdict_failed: unique_delivery, loss_accounting, eventual_completion |
| unoptimized.peer_restart=10.0.r4.04ea9f1e2f | excluded | verdict_failed: unique_delivery, loss_accounting, eventual_completion |
| unoptimized.peer_restart=10.0.r5.50bae2bf66 | excluded | verdict_failed: unique_delivery, loss_accounting, eventual_completion |
| unoptimized.peer_restart=2.0.r1.36319e8f28 | excluded | verdict_failed: unique_delivery, loss_accounting, eventual_completion |
| unoptimized.peer_restart=2.0.r2.6c4dcabd5c | excluded | verdict_failed: unique_delivery, loss_accounting, eventual_completion |
| unoptimized.peer_restart=2.0.r3.0954295eae | excluded | verdict_failed: unique_delivery, loss_accounting, eventual_completion |
| unoptimized.peer_restart=2.0.r4.e40e253d15 | excluded | verdict_failed: unique_delivery, loss_accounting, eventual_completion |
| unoptimized.peer_restart=2.0.r5.c90eab347c | excluded | verdict_failed: unique_delivery, loss_accounting, eventual_completion |
