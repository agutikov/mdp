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
| power | profile balanced, mains on |
| build | release O3 |
| interfaces | lo mtu 65536 |
| label | orientation only: profile=balanced, ac=True, governor=powersave |
| commit | 31f4656352b6, 484319daabbc, 76411468b837, 7c9e522b2f33, 8996c066b62e |
| runs | 356 |

| field | value |
| --- | --- |
| kernel | 7.3.4-3-MANJARO |
| cpu | Intel(R) Core(TM) i9-14900HX, 32 logical |
| governor | powersave x32 |
| power | profile performance, mains on |
| build | release O3 |
| interfaces | lo mtu 65536 |
| label | measurement host: AC power, profile=performance, governor=powersave |
| commit | 213877bb54f7, 382614a50500, a0411596e25e, c473e7a49c9a |
| runs | 729 |

## reqresp_burst_loss

Parameter `burst_loss`; median of `messages_per_s` with the spread (range / median) in brackets; `*` marks a point with orientation-only runs; `-` no numbers. Full page: [reqresp_burst_loss.md](reqresp_burst_loss.md).

| burst_loss | unoptimized |
| --- | --- |
| 1/16 | 10666 (1.6%)* |
| 1/1 | 10723 (1.2%)* |
| 1/4 | 10806 (0.9%)* |
| 1/64 | 10296 (0.0%)* |

## reqresp_cores

Parameter `cores`; median of `messages_per_s` with the spread (range / median) in brackets; `*` marks a point with orientation-only runs; `-` no numbers. Full page: [reqresp_cores.md](reqresp_cores.md).

| cores | tcp_framed | udp_mmsg | unoptimized |
| --- | --- | --- | --- |
| 1 | 95603 (0.3%)* | 101689 (0.3%)* | 37933 (3.7%)* |
| 2 | 143251 (1.4%)* | 190281 (0.7%)* | 31455 (1.5%)* |
| 4 | 146041 (6.8%)* | 190616 (3.3%)* | 28427 (0.9%)* |
| 8 | 150143 (0.5%)* | 190287 (0.5%)* | 30124 (2.0%)* |
| unrestricted | 150019 (0.5%)* | 190193 (0.8%)* | 30245 (5.0%)* |

## reqresp_duplication

Parameter `duplication`; median of `messages_per_s` with the spread (range / median) in brackets; `*` marks a point with orientation-only runs; `-` no numbers. Full page: [reqresp_duplication.md](reqresp_duplication.md).

| duplication | unoptimized |
| --- | --- |
| 0 | 33031 (2.4%)* |
| 0.1 | 33458 (2.2%)* |
| 1 | 33676 (2.0%)* |
| 5 | 33998 (3.5%)* |
| 10 | 34174 (2.6%)* |

## reqresp_fairness_overload

Parameter `peers`; median of `messages_per_s` with the spread (range / median) in brackets; `*` marks a point with orientation-only runs; `-` no numbers. Full page: [reqresp_fairness_overload.md](reqresp_fairness_overload.md).

| peers | tcp_framed | unoptimized |
| --- | --- | --- |
| 2 | 114210 (2.2%)* | 20205 (1.9%)* |
| 4 | 113860 (0.9%)* | 38521 (1.1%)* |
| 8 | 113250 (0.6%)* | 73371 (0.8%)* |
| 16 | 113932 (0.8%)* | 119076 (0.9%)* |

## reqresp_hold_message

Parameter `hold`; median of `messages_per_s` with the spread (range / median) in brackets; `*` marks a point with orientation-only runs; `-` no numbers. Full page: [reqresp_hold_message.md](reqresp_hold_message.md).

| hold | unoptimized |
| --- | --- |
| 0 | 11003 (1.7%)* |
| 1 | 10966 (0.7%)* |
| 5 | 10582 (0.6%)* |
| 10 | 8440 (0.6%)* |

## reqresp_incast

Parameter `peers`; median of `messages_per_s` with the spread (range / median) in brackets; `*` marks a point with orientation-only runs; `-` no numbers. Full page: [reqresp_incast.md](reqresp_incast.md).

| peers | tcp_framed | unoptimized |
| --- | --- | --- |
| 1 | 88535 (0.3%)* | 10251 (2.6%)* |
| 2 | 114168 (1.5%)* | 20907 (3.0%)* |
| 4 | 113773 (0.6%)* | 40340 (0.8%)* |
| 8 | 113554 (2.9%)* | 74696 (0.9%)* |
| 16 | 114191 (4.1%)* | 117796 (0.5%)* |
| 32 | 117416 (2.9%)* | 133539 (1.3%)* |
| 64 | 150543 (2.3%)* | 182402 (21.1%)* |

## reqresp_loss

Parameter `loss`; median of `messages_per_s` with the spread (range / median) in brackets; `*` marks a point with orientation-only runs; `-` no numbers. Full page: [reqresp_loss.md](reqresp_loss.md).

| loss | unoptimized |
| --- | --- |
| 0 | 28592 (1.4%)* |
| 0.1 | 24828 (1.6%)* |
| 1 | 10896 (3.6%)* |
| 5 | 2677 (4.1%)* |

## reqresp_mixed_loss

Parameter `loss`; median of `messages_per_s` with the spread (range / median) in brackets; `*` marks a point with orientation-only runs; `-` no numbers. Full page: [reqresp_mixed_loss.md](reqresp_mixed_loss.md).

| loss | unoptimized |
| --- | --- |
| 0.1 | 24505 (4.2%)* |
| 1 | 10934 (2.4%)* |
| 5 | 2758 (3.1%)* |

## reqresp_mixed_transfer_256mib

Parameter `transfer`; median of `messages_per_s` with the spread (range / median) in brackets; `*` marks a point with orientation-only runs; `-` no numbers. Full page: [reqresp_mixed_transfer_256mib.md](reqresp_mixed_transfer_256mib.md).

| transfer | unoptimized |
| --- | --- |
| 0 | 28449 (1.2%)* |
| 256MiB | 20078 (6.1%)* |

## reqresp_mixed_transfer_64mib

Parameter `transfer`; median of `messages_per_s` with the spread (range / median) in brackets; `*` marks a point with orientation-only runs; `-` no numbers. Full page: [reqresp_mixed_transfer_64mib.md](reqresp_mixed_transfer_64mib.md).

| transfer | unoptimized |
| --- | --- |
| 0 | 28473 (0.8%)* |
| 64MiB | 25136 (5.9%)* |

## reqresp_offered_load

Parameter `offered_load`; median of `messages_per_s` with the spread (range / median) in brackets; `*` marks a point with orientation-only runs; `-` no numbers. Full page: [reqresp_offered_load.md](reqresp_offered_load.md).

| offered_load | tcp_framed | udp_mmsg | unoptimized |
| --- | --- | --- | --- |
| 10 | 9229 (0.0%)* | 13040 (0.0%)* | 3462 (0.0%)* |
| 25 | 23419 (0.0%)* | 32564 (0.0%)* | 8624 (0.0%)* |
| 50 | 45089 (0.0%)* | 63928 (0.0%)* | 17142 (0.0%)* |
| 75 | 69752 (0.0%)* | 93278 (0.0%)* | 25650 (0.0%)* |
| 90 | 78358 (0.0%)* | 117550 (0.3%)* | 31158 (0.1%)* |
| 100 | 93861 (4.1%)* | 130635 (4.3%)* | 32648 (1.6%)* |
| overload | 92281 (3.3%)* | 130974 (2.2%)* | 32364 (2.0%)* |

## reqresp_outage

Parameter `outage`; median of `messages_per_s` with the spread (range / median) in brackets; `*` marks a point with orientation-only runs; `-` no numbers. Full page: [reqresp_outage.md](reqresp_outage.md).

| outage | unoptimized |
| --- | --- |
| 0 | 32846 (2.0%)* |
| 0.5 | 34875 (2.3%)* |
| 2 | 32625 (2.4%)* |
| 5 | 26584 (5.0%)* |

## reqresp_outstanding_mtu1500

Parameter `outstanding`; median of `messages_per_s` with the spread (range / median) in brackets; `*` marks a point with orientation-only runs; `-` no numbers. Full page: [reqresp_outstanding_mtu1500.md](reqresp_outstanding_mtu1500.md).

| outstanding | tcp_framed | udp_mmsg | unoptimized |
| --- | --- | --- | --- |
| 1 | 59136 (6.6%)* | 54098 (9.4%)* | 699.9 (3.1%)* |
| 2 | 81583 (5.2%)* | 97385 (5.1%)* | 1350 (2.0%)* |
| 4 | 98800 (5.6%)* | 102582 (8.0%)* | 2568 (2.3%)* |
| 8 | 114784 (6.2%)* | 106352 (6.8%)* | 4773 (1.9%)* |
| 16 | 118584 (9.1%)* | 111370 (7.7%)* | 8915 (3.2%)* |
| 32 | 132086 (11.8%)* | 112598 (6.7%)* | 16772 (5.1%)* |
| 64 | 144096 (12.6%)* | 117098 (5.9%)* | 31688 (6.1%)* |
| 128 | 140825 (8.2%)* | 117295 (6.4%)* | 65073 (6.3%)* |
| 256 | 139298 (5.6%)* | 113551 (5.1%)* | 74902 (21.5%)* |
| 512 | 147480 (3.3%)* | 115951 (5.7%)* | 89665 (7.1%)* |
| 1024 | 150673 (4.1%)* | - | 93032 (8.2%)* |
| 2048 | 155848 (4.4%)* | - | 88542 (13.4%)* |
| 4096 | - | - | 66665 (21.2%)* |

## reqresp_outstanding_mtu9000

Parameter `outstanding`; median of `messages_per_s` with the spread (range / median) in brackets; `*` marks a point with orientation-only runs; `-` no numbers. Full page: [reqresp_outstanding_mtu9000.md](reqresp_outstanding_mtu9000.md).

| outstanding | tcp_framed | udp_mmsg | unoptimized |
| --- | --- | --- | --- |
| 1 | 62473 (0.5%)* | 65091 (0.5%)* | 734.7 (2.9%)* |
| 2 | 85063 (0.9%)* | 85944 (1.5%)* | 1413 (3.1%)* |
| 4 | 101632 (1.1%)* | 153201 (7.1%)* | 2654 (1.1%)* |
| 8 | 114467 (2.7%)* | 176760 (3.4%)* | 4861 (0.8%)* |
| 16 | 119313 (5.6%)* | 178669 (2.4%)* | 8732 (1.8%)* |
| 32 | 131579 (8.7%)* | 185080 (4.3%)* | 15974 (0.9%)* |
| 64 | 146353 (1.5%)* | 189600 (5.9%)* | 28656 (1.4%)* |
| 128 | 145784 (4.9%)* | 190584 (1.4%)* | 54973 (2.4%)* |
| 256 | 143624 (0.5%)* | 190721 (0.8%)* | 94955 (0.6%)* |
| 512 | 151162 (0.6%)* | 191927 (0.5%)* | 130219 (0.7%)* |
| 1024 | 156170 (0.6%)* | - | 143666 (0.7%)* |
| 2048 | 160681 (0.2%)* | - | 143293 (0.8%)* |
| 4096 | - | - | 142289 (0.6%)* |

## reqresp_peer_restart

Parameter `peer_restart`; median of `messages_per_s` with the spread (range / median) in brackets; `*` marks a point with orientation-only runs; `-` no numbers. Full page: [reqresp_peer_restart.md](reqresp_peer_restart.md).

| peer_restart | unoptimized |
| --- | --- |
| 0.5 | - |
| 2 | - |
| 10 | - |

## reqresp_read_outstanding

Parameter `outstanding`; median of `messages_per_s` with the spread (range / median) in brackets; `*` marks a point with orientation-only runs; `-` no numbers. Full page: [reqresp_read_outstanding.md](reqresp_read_outstanding.md).

| outstanding | unoptimized |
| --- | --- |
| 1 | 785.7 (2.7%)* |
| 2 | 1547 (2.6%)* |
| 4 | 2939 (3.3%)* |
| 8 | 5321 (1.4%)* |
| 16 | 9310 (2.9%)* |
| 32 | 17603 (1.1%)* |
| 64 | 32736 (3.3%)* |
| 128 | 63635 (1.8%)* |
| 256 | 103016 (0.5%)* |
| 512 | 148502 (0.8%)* |
| 1024 | 179555 (1.0%)* |
| 2048 | 182432 (1.2%)* |
| 4096 | 181338 (1.4%)* |

## reqresp_recovery_burst

Parameter `burst_drop`; median of `messages_per_s` with the spread (range / median) in brackets; `*` marks a point with orientation-only runs; `-` no numbers. Full page: [reqresp_recovery_burst.md](reqresp_recovery_burst.md).

| burst_drop | unoptimized |
| --- | --- |
| 1 | 33787 (4.7%)* |
| 4 | 33971 (1.6%)* |
| 16 | 34047 (6.5%)* |
| 64 | 33305 (2.2%)* |
| 256 | 21421 (3.5%)* |

## reqresp_reordering

Parameter `reorder`; median of `messages_per_s` with the spread (range / median) in brackets; `*` marks a point with orientation-only runs; `-` no numbers. Full page: [reqresp_reordering.md](reqresp_reordering.md).

| reorder | unoptimized |
| --- | --- |
| 0 | 32932 (2.9%)* |
| 1 | 32904 (4.3%)* |
| 5 | 29576 (3.4%)* |
| 10 | 26783 (2.6%)* |
| 25 | 20540 (0.5%)* |

## reqresp_size

Parameter `size`; median of `messages_per_s` with the spread (range / median) in brackets; `*` marks a point with orientation-only runs; `-` no numbers. Full page: [reqresp_size.md](reqresp_size.md).

| size | tcp_framed | udp_mmsg | unoptimized |
| --- | --- | --- | --- |
| 64B | 439219 (7.6%)* | 767777 (6.7%)* | 31951 (4.2%)* |
| 512B | 360003 (7.5%)* | 573035 (6.8%)* | 31090 (3.8%)* |
| 1KiB | 301131 (5.7%)* | 443485 (4.8%)* | 30668 (2.6%)* |
| 4KiB | 138980 (9.8%)* | 185157 (5.7%)* | 28788 (5.0%)* |
| 16KiB | 37802 (4.4%)* | 46709 (3.2%)* | 28205 (3.2%)* |
| 64KiB | 10846 (2.4%)* | - | 12851 (4.5%)* |

## reqresp_size_boundary

Parameter `size`; median of `messages_per_s` with the spread (range / median) in brackets; `*` marks a point with orientation-only runs; `-` no numbers. Full page: [reqresp_size_boundary.md](reqresp_size_boundary.md).

| size | tcp_framed | unoptimized |
| --- | --- | --- |
| 4KiB | 138621 (6.0%)* | 28759 (1.3%)* |
| 4160B | 138315 (3.7%)* | 30165 (3.3%)* |

## reqresp_topology

Parameter `topology`; median of `messages_per_s` with the spread (range / median) in brackets; `*` marks a point with orientation-only runs; `-` no numbers. Full page: [reqresp_topology.md](reqresp_topology.md).

| topology | tcp_framed | unoptimized |
| --- | --- | --- |
| 1:1 | 88159 (3.7%)* | 10434 (5.0%)* |
| 1:N | - | 12476 (0.9%)* |
| N:1 | 114026 (0.8%)* | 40388 (1.7%)* |
| N:N | - | 48233 (1.5%)* |

## reqresp_write_outstanding

Parameter `outstanding`; median of `messages_per_s` with the spread (range / median) in brackets; `*` marks a point with orientation-only runs; `-` no numbers. Full page: [reqresp_write_outstanding.md](reqresp_write_outstanding.md).

| outstanding | unoptimized |
| --- | --- |
| 1 | 778.0 (1.9%)* |
| 2 | 1504 (3.4%)* |
| 4 | 2868 (3.6%)* |
| 8 | 5233 (3.4%)* |
| 16 | 9256 (3.1%)* |
| 32 | 16693 (1.7%)* |
| 64 | 29992 (1.9%)* |
| 128 | 61118 (4.6%)* |
| 256 | 99097 (0.9%)* |
| 512 | 146799 (0.4%)* |
| 1024 | 178547 (0.7%)* |
| 2048 | 182963 (1.3%)* |
| 4096 | 182519 (0.5%)* |
