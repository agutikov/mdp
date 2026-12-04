# Class `iops`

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
| commit | 484319daabbc, 5ad1091fd181, 7c9e522b2f33 |
| runs | 218 |

| field | value |
| --- | --- |
| kernel | 7.3.4-3-MANJARO |
| cpu | Intel(R) Core(TM) i9-14900HX, 32 logical |
| governor | powersave x32 |
| power | profile performance, mains on |
| build | release O3 |
| interfaces | lo mtu 65536 |
| label | measurement host: AC power, profile=performance, governor=powersave |
| commit | 382614a50500, 975e2ede86c4, 9ce03a2ba656, a0411596e25e, a1763310baf1, c473e7a49c9a |
| runs | 301 |

## blocksize_iops

Parameter `block_size`; median of `messages_per_s` with the spread (range / median) in brackets; `*` marks a point with orientation-only runs; `-` no numbers. Full page: [blocksize_iops.md](blocksize_iops.md).

| block_size | unoptimized |
| --- | --- |
| 1KiB | 341028 (0.9%)* |
| 4KiB | 337495 (4.8%)* |
| 8KiB | 343498 (0.5%)* |

## cores_iops

Parameter `cores`; median of `messages_per_s` with the spread (range / median) in brackets; `*` marks a point with orientation-only runs; `-` no numbers. Full page: [cores_iops.md](cores_iops.md).

| cores | iperf_tcp | original | tcp_framed | udp_mmsg | unoptimized |
| --- | --- | --- | --- | --- | --- |
| 1 | - | - | 336356 (2.4%)* | 406789 (1.7%)* | 189276 (4.8%)* |
| 2 | - | - | 479078 (4.5%)* | 710682 (0.6%)* | 334595 (9.5%)* |
| 4 | - | - | 488517 (2.5%)* | 724395 (0.7%)* | 343602 (5.5%)* |
| 8 | - | - | 490199 (3.4%)* | 721676 (0.9%)* | 349296 (0.5%)* |
| unrestricted | - | - | 488042 (4.5%)* | 722779 (2.4%)* | 340962 (5.5%)* |

## loss_wide

Parameter `loss`; median of `messages_per_s` with the spread (range / median) in brackets; `*` marks a point with orientation-only runs; `-` no numbers. Full page: [loss_wide.md](loss_wide.md).

| loss | unoptimized |
| --- | --- |
| 0 | 339411 (5.9%)* |
| 0.001 | 337848 (9.6%)* |
| 0.01 | 301043 (21.0%)* |
| 0.1 | 222081 (32.8%)* |
| 0.5 | 140825 (17.0%)* |
| 1 | 117481 (14.3%)* |
| 5 | 44098 (26.7%)* |
| 10 | 16747 (103.5%)* |
| 25 | 393.6 (132.1%)* |

## loss_wide_shim

Parameter `loss`; median of `messages_per_s` with the spread (range / median) in brackets; `*` marks a point with orientation-only runs; `-` no numbers. Full page: [loss_wide_shim.md](loss_wide_shim.md).

| loss | unoptimized |
| --- | --- |
| 0 | 342407 (1.3%)* |
| 0.001 | 323483 (0.3%)* |
| 0.01 | 316246 (0.7%)* |
| 0.1 | 260262 (5.6%)* |
| 0.5 | 145020 (19.3%)* |
| 1 | 107035 (6.6%)* |
| 5 | 40866 (18.8%)* |
| 10 | 21832 (34.2%)* |
| 25 | 609.9 (44.9%)* |

## msgsize_iops

Parameter `size`; median of `messages_per_s` with the spread (range / median) in brackets; `*` marks a point with orientation-only runs; `-` no numbers. Full page: [msgsize_iops.md](msgsize_iops.md).

| size | iperf_tcp | iperf_udp | tcp_framed | udp_mmsg | udp_raw | unoptimized |
| --- | --- | --- | --- | --- | --- | --- |
| 64B | - | - | 616642 (2.1%)* | 986950 (3.8%)* | 890107 (2.2%)* | 425203 (1.3%)* |
| 128B | - | - | 598240 (5.9%)* | 960246 (4.8%)* | 861217 (1.0%)* | 424583 (1.3%)* |
| 256B | - | - | 580269 (3.7%)* | 918280 (3.8%)* | 815418 (13.2%)* | 421277 (1.4%)* |
| 512B | - | - | 527472 (2.7%)* | 857205 (2.0%)* | 736154 (6.0%)* | 407614 (1.8%)* |
| 1KiB | - | - | 467921 (2.3%)* | 696561 (1.1%)* | 616630 (2.2%)* | 341759 (5.7%)* |

## offered_load_iops

Parameter `offered_load`; median of `messages_per_s` with the spread (range / median) in brackets; `*` marks a point with orientation-only runs; `-` no numbers. Full page: [offered_load_iops.md](offered_load_iops.md).

| offered_load | iperf_udp | tcp_framed | udp_mmsg | unoptimized |
| --- | --- | --- | --- | --- |
| 10 | - | 33005 (0.0%)* | 49019 (0.0%)* | 21847 (0.0%)* |
| 25 | - | 82984 (0.0%)* | 124198 (0.0%)* | 60719 (0.0%)* |
| 50 | - | 164116 (0.0%)* | 244156 (0.0%)* | 121582 (0.0%)* |
| 75 | - | 252033 (0.0%)* | 370285 (0.0%)* | 187063 (0.0%)* |
| 90 | - | 299202 (0.0%)* | 439986 (0.0%)* | 218790 (0.0%)* |
| 100 | - | 330418 (1.6%)* | 488270 (0.8%)* | 238702 (0.0%)* |
| overload | - | 331081 (1.4%)* | 491535 (0.8%)* | 142959 (17.6%)* |

## pattern_oneway

Parameter `pattern`; median of `messages_per_s` with the spread (range / median) in brackets; `*` marks a point with orientation-only runs; `-` no numbers. Full page: [pattern_oneway.md](pattern_oneway.md).

| pattern | unoptimized |
| --- | --- |
| bi | 308035 (4.0%)* |
| uni | 255252 (8.2%)* |

## peer_restart_oneway

Parameter `peer_restart`; median of `messages_per_s` with the spread (range / median) in brackets; `*` marks a point with orientation-only runs; `-` no numbers. Full page: [peer_restart_oneway.md](peer_restart_oneway.md).

| peer_restart | unoptimized |
| --- | --- |
| 0.5 | - |
| 2 | - |
| 10 | - |

## peers_iops

Parameter `peers`; median of `messages_per_s` with the spread (range / median) in brackets; `*` marks a point with orientation-only runs; `-` no numbers. Full page: [peers_iops.md](peers_iops.md).

| peers | tcp_framed | udp_mmsg | unoptimized |
| --- | --- | --- | --- |
| 1 | 326887 (4.9%)* | 493033 (2.1%)* | 247421 (4.4%)* |
| 2 | 794979 (51.6%)* | 970944 (1.9%)* | 233186 (7.0%)* |
| 4 | 1278652 (2.3%)* | - | 299582 (34.1%)* |
| 8 | 1259483 (1.6%)* | - | 320842 (11.7%)* |
| 16 | 1266169 (0.7%)* | - | 289851 (13.5%)* |
| 32 | 1309724 (1.5%)* | - | 252868 (13.6%)* |
| 64 | 1627764 (11.8%)* | - | 299755 (-)* |

## tcp_buffer_iops

Parameter `tcp_buffer`; median of `messages_per_s` with the spread (range / median) in brackets; `*` marks a point with orientation-only runs; `-` no numbers. Full page: [tcp_buffer_iops.md](tcp_buffer_iops.md).

| tcp_buffer | tcp_framed |
| --- | --- |
| 64B | 345552 (0.8%)* |
| 512B | 1137338 (58.7%)* |
| 4KiB | 474187 (4.2%)* |
| 32KiB | 483890 (1.8%)* |
| 128KiB | 484266 (1.7%)* |

## topology_iops

Parameter `topology`; median of `messages_per_s` with the spread (range / median) in brackets; `*` marks a point with orientation-only runs; `-` no numbers. Full page: [topology_iops.md](topology_iops.md).

| topology | tcp_framed | udp_mmsg | unoptimized |
| --- | --- | --- | --- |
| 1:1 | 333134 (0.8%)* | 487352 (2.3%)* | 246432 (7.9%)* |
| 1:N | - | - | 442785 (2.2%)* |
| N:1 | 1276667 (1.0%)* | - | 254765 (51.7%)* |
| N:N | - | - | 894012 (2.5%)* |
