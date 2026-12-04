# peer_restart_oneway

Class `iops`; sweep file `tools/bench/sweeps/peer_restart_oneway.toml`; varied parameter `peer_restart`; primary metric `messages_per_s` (msg/s).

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
| commit | 8996c066b62e |
| runs | 15 |

## Points

One row per variant and value: the median of the repeats that count, their smallest and largest, the interquartile range, and the spread by the sweep's own statistic (range / median, limit 25 %). A point with no eligible run has no numbers.

| value | variant | status | runs used / read | median | min .. max | IQR (q1 .. q3) | spread | rtt p50 us | rtt p99 us | rtt p99.9 us | cpu ns per message | commit |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| 0.5 | unoptimized | no numbers | 0 / 5 | - | - | - | - | - | - | - | - | - |
| 2 | unoptimized | no numbers | 0 / 5 | - | - | - | - | - | - | - | - | - |
| 10 | unoptimized | no numbers | 0 / 5 | - | - | - | - | - | - | - | - | - |

Median, min, max and IQR are of `messages_per_s`. Every column is in `peer_restart_oneway.csv`.

## Comparison with the reference variant

No variant has numbers beside a reference at the same value.

## Runs not in the numbers

Listed, never hidden, never in a median.

| run | kind | reasons |
| --- | --- | --- |
| unoptimized.peer_restart=0.5.r1.7aa0c731f0 | excluded | verdict_failed: unique_delivery, loss_accounting, eventual_completion |
| unoptimized.peer_restart=0.5.r2.72c91b0b32 | excluded | verdict_failed: unique_delivery, loss_accounting, eventual_completion |
| unoptimized.peer_restart=0.5.r3.64fb22dce2 | excluded | verdict_failed: unique_delivery, loss_accounting, eventual_completion |
| unoptimized.peer_restart=0.5.r4.156f18375b | excluded | verdict_failed: unique_delivery, loss_accounting, eventual_completion |
| unoptimized.peer_restart=0.5.r5.ce98277bc1 | excluded | verdict_failed: unique_delivery, loss_accounting, eventual_completion |
| unoptimized.peer_restart=10.0.r1.8240a1ad70 | excluded | verdict_failed: unique_delivery, loss_accounting, eventual_completion |
| unoptimized.peer_restart=10.0.r2.871f4b8b9b | excluded | verdict_failed: unique_delivery, loss_accounting, eventual_completion |
| unoptimized.peer_restart=10.0.r3.22a4fecee3 | excluded | verdict_failed: unique_delivery, loss_accounting, eventual_completion |
| unoptimized.peer_restart=10.0.r4.9d90fe841a | excluded | verdict_failed: unique_delivery, loss_accounting, eventual_completion |
| unoptimized.peer_restart=10.0.r5.b4179e7655 | excluded | verdict_failed: unique_delivery, loss_accounting, eventual_completion |
| unoptimized.peer_restart=2.0.r1.c1935c7e63 | excluded | verdict_failed: unique_delivery, loss_accounting, eventual_completion |
| unoptimized.peer_restart=2.0.r2.85fd2a32a9 | excluded | verdict_failed: unique_delivery, loss_accounting, eventual_completion |
| unoptimized.peer_restart=2.0.r3.74460b659c | excluded | verdict_failed: unique_delivery, loss_accounting, eventual_completion |
| unoptimized.peer_restart=2.0.r4.cf7caa57ab | excluded | verdict_failed: unique_delivery, loss_accounting, eventual_completion |
| unoptimized.peer_restart=2.0.r5.600951d45b | excluded | verdict_failed: unique_delivery, loss_accounting, eventual_completion |
