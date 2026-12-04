# Raw baselines and ceilings

Label of every number: **orientation only, profile=balanced, governor=powersave**. Stage pages this section corresponds to: S2.

## Tables of the sweeps

### `msgsize_iops`

Class `iops`, varied parameter `size`, primary metric `messages_per_s`; every cell is the median of the counted repeats (spread: range over median) read from `tables/msgsize_iops.csv`. Re-take: `python3 tools/bench/run.py msgsize_iops --runs-dir <DATA>/runs`, then `python3 tools/bench/report.py <DATA>/runs --sweep msgsize_iops --out <DATA>/report/tables --orientation`. Full page: [tables/msgsize_iops.md](../tables/msgsize_iops.md).

| size | tcp_framed | udp_mmsg | unoptimized |
| --- | --- | --- | --- |
| 1KiB | 480917 (2.5%) | 717642 (3.8%) | 319034 (2.2%) |
| 64B | 595404 (3.4%) | 900907 (2.2%) | 397181 (2.5%) |

Ratio of each variant's median to `unoptimized` at the same value (`=` marks a ratio within the noise bound of the point, the larger of the class's and the listed points'; the bound is in `tables/msgsize_iops.compare.csv`):

| size | tcp_framed | udp_mmsg |
| --- | --- | --- |
| 1KiB | 1.507 | 2.249 |
| 64B | 1.499 | 2.268 |

### `msgsize_bulk`

Class `bulk`, varied parameter `size`, primary metric `payload_gbytes_per_s`; every cell is the median of the counted repeats (spread: range over median) read from `tables/msgsize_bulk.csv`. Re-take: `python3 tools/bench/run.py msgsize_bulk --runs-dir <DATA>/runs`, then `python3 tools/bench/report.py <DATA>/runs --sweep msgsize_bulk --out <DATA>/report/tables --orientation`. Full page: [tables/msgsize_bulk.md](../tables/msgsize_bulk.md).

| size | tcp_framed | udp_mmsg | unoptimized |
| --- | --- | --- | --- |
| 1MiB | 1.85735 (2.5%) | 0.6883 (3.1%) | 0.777271 (1.3%) |

Ratio of each variant's median to `unoptimized` at the same value (`=` marks a ratio within the noise bound of the point, the larger of the class's and the listed points'; the bound is in `tables/msgsize_bulk.compare.csv`):

| size | tcp_framed | udp_mmsg |
| --- | --- | --- |
| 1MiB | 2.390 | 0.886 |

### `cores_iops`

Class `iops`, varied parameter `cores`, primary metric `messages_per_s`; every cell is the median of the counted repeats (spread: range over median) read from `tables/cores_iops.csv`. Re-take: `python3 tools/bench/run.py cores_iops --runs-dir <DATA>/runs`, then `python3 tools/bench/report.py <DATA>/runs --sweep cores_iops --out <DATA>/report/tables --orientation`. Full page: [tables/cores_iops.md](../tables/cores_iops.md).

| cores | tcp_framed | udp_mmsg | unoptimized |
| --- | --- | --- | --- |
| 1 | 295552 (1.3%) | 445200 (2.4%) | 201562 (1.6%) |
| 4 | 601187 (2.7%) | 913482 (1.7%) | 398173 (3.2%) |

Ratio of each variant's median to `unoptimized` at the same value (`=` marks a ratio within the noise bound of the point, the larger of the class's and the listed points'; the bound is in `tables/cores_iops.compare.csv`):

| cores | tcp_framed | udp_mmsg |
| --- | --- | --- |
| 1 | 1.466 | 2.209 |
| 4 | 1.510 | 2.294 |

### `reqresp_cores`

Class `reqresp`, varied parameter `cores`, primary metric `messages_per_s`; every cell is the median of the counted repeats (spread: range over median) read from `tables/reqresp_cores.csv`. Re-take: `python3 tools/bench/run.py reqresp_cores --runs-dir <DATA>/runs`, then `python3 tools/bench/report.py <DATA>/runs --sweep reqresp_cores --out <DATA>/report/tables --orientation`. Full page: [tables/reqresp_cores.md](../tables/reqresp_cores.md).

| cores | tcp_framed | udp_mmsg | unoptimized |
| --- | --- | --- | --- |
| 1 | 28855.1 (2.5%) | 39193.5 (2.6%) | 48054.3 (3.2%) |
| 4 | 86994.6 (3.7%) | 116216 (3.3%) | 143019 (2.8%) |

Ratio of each variant's median to `unoptimized` at the same value (`=` marks a ratio within the noise bound of the point, the larger of the class's and the listed points'; the bound is in `tables/reqresp_cores.compare.csv`):

| cores | tcp_framed | udp_mmsg |
| --- | --- | --- |
| 1 | 0.600 | 0.816 |
| 4 | 0.608 | 0.813 |

## Readers over the runs

### ceilings-iops

Command: `python3 tools/bench/ceilings.py <DATA>/runs msgsize_iops --variants tcp_framed,udp_mmsg,udp_raw,iperf_tcp,iperf_udp`. Output: [derived/ceilings-iops.md](../derived/ceilings-iops.md).

##### `msgsize_iops` (class iops, varied `size`; rate is msg/s)

| size | variant | runs counted / read | median | min .. max | spread (range / median) | cpu ns per message | GB/s payload (median) |
| --- | --- | --- | --- | --- | --- | --- | --- |
| 1KiB | tcp_framed | 5 / 5 | 480917 | 471544 .. 483464 | 2.5 % | 1.194e+04 | 0.4925 |
| 1KiB | udp_mmsg | 5 / 5 | 717642 | 706729 .. 733829 | 3.8 % | 1.204e+04 | 0.7349 |
| 64B | tcp_framed | 5 / 5 | 595404 | 591462 .. 611430 | 3.4 % | 1.19e+04 | 0.03811 |
| 64B | udp_mmsg | 5 / 5 | 900907 | 890787 .. 910598 | 2.2 % | 1.204e+04 | 0.05766 |

### ceilings-bulk

Command: `python3 tools/bench/ceilings.py <DATA>/runs msgsize_bulk --variants tcp_framed,udp_mmsg,iperf_tcp`. Output: [derived/ceilings-bulk.md](../derived/ceilings-bulk.md).

##### `msgsize_bulk` (class bulk, varied `size`; rate is GB/s payload)

| size | variant | runs counted / read | median | min .. max | spread (range / median) | cpu ns per byte | GB/s payload (median) |
| --- | --- | --- | --- | --- | --- | --- | --- |
| 1MiB | tcp_framed | 5 / 5 | 1.85735 | 1.84971 .. 1.89605 | 2.5 % | 0.01137 | 1.857 |
| 1MiB | udp_mmsg | 5 / 5 | 0.6883 | 0.680596 .. 0.70172 | 3.1 % | 0.01134 | 0.6883 |

### ceilings-tcp-buffer

Not produced: not run: no sweep of tcp_buffer_iops ran in this directory.

### ceilings-cores

Command: `python3 tools/bench/ceilings.py <DATA>/runs cores_iops --variants tcp_framed,udp_mmsg,iperf_tcp`. Output: [derived/ceilings-cores.md](../derived/ceilings-cores.md).

##### `cores_iops` (class iops, varied `cores`; rate is msg/s)

| cores | variant | runs counted / read | median | min .. max | spread (range / median) | cpu ns per message | GB/s payload (median) |
| --- | --- | --- | --- | --- | --- | --- | --- |
| 1 | tcp_framed | 5 / 5 | 295552 | 294707 .. 298691 | 1.3 % | 1.198e+04 | 0.07566 |
| 1 | udp_mmsg | 5 / 5 | 445200 | 441074 .. 451604 | 2.4 % | 1.196e+04 | 0.114 |
| 4 | tcp_framed | 5 / 5 | 601187 | 594682 .. 610986 | 2.7 % | 1.217e+04 | 0.1539 |
| 4 | udp_mmsg | 5 / 5 | 913482 | 900558 .. 916312 | 1.7 % | 1.209e+04 | 0.2339 |

### ceilings-reqresp-cores

Command: `python3 tools/bench/ceilings.py <DATA>/runs reqresp_cores --variants tcp_framed,udp_mmsg`. Output: [derived/ceilings-reqresp-cores.md](../derived/ceilings-reqresp-cores.md).

##### `reqresp_cores` (class reqresp, varied `cores`; rate is msg/s)

| cores | variant | runs counted / read | median | min .. max | spread (range / median) | cpu ns per message | GB/s payload (median) |
| --- | --- | --- | --- | --- | --- | --- | --- |
| 1 | tcp_framed | 5 / 5 | 28855.1 | 28188.5 .. 28902 | 2.5 % | 1.212e+04 | 0.1182 |
| 1 | udp_mmsg | 5 / 5 | 39193.5 | 38526.9 .. 39531.1 | 2.6 % | 1.199e+04 | 0.1605 |
| 4 | tcp_framed | 5 / 5 | 86994.6 | 83885.5 .. 87061.3 | 3.7 % | 1.197e+04 | 0.3563 |
| 4 | udp_mmsg | 5 / 5 | 116216 | 115057 .. 118918 | 3.3 % | 1.214e+04 | 0.476 |

### crossovers

Command: `python3 tools/bench/lib/suite_report.py crossovers <DATA>/runs --sweeps msgsize_iops,reqresp_outstanding_mtu9000,msgsize_bulk`. Output: [derived/crossovers.md](../derived/crossovers.md).

### Crossover points

Rule: for a sweep whose varied parameter is a number, the library variant against each other variant with counted medians at two or more values in common: the difference of the primary medians, library minus other, at the values in order. Where its sign changes between two neighbouring values the crossing is interpolated linearly between those two points, $x^* = x_i + (x_{i+1} - x_i) \, d_i / (d_i - d_{i+1})$ (the difference $d$ at the two points). The interval is what the noise bounds allow: each point's medians may each be off by the point's bound (the larger bound of the two sides: the class's, or a listed point's own), so the crossing is interpolated again with the library's curve raised and the other lowered by the bound, and with the library's lowered and the other raised; the interval is the span of the three crossings, clipped to the two points around the crossing (the data say nothing between them). No sign change: `no crossing in the range`, with who is ahead. A ratio within the bound of its point is `within noise` there. Command: `python3 tools/bench/lib/suite_report.py crossovers <DATA>/runs`; the medians are those of `tables/<sweep>.csv`.

#### `msgsize_iops`

The varied parameter (`size`) has values that are not numbers: no crossover is computed.

#### `reqresp_outstanding_mtu9000`

Class `reqresp`, primary metric `messages_per_s`, parameter `outstanding`.

| pair | where | crossing at (outstanding) | interval the noise bounds allow | what it means |
| --- | --- | --- | --- | --- |
| unoptimized against tcp_framed | between 64 and 256 | 87.36 | 64 .. 122.5 (clipped to the two points) | ahead from here up |
| unoptimized against udp_mmsg | between 64 and 256 | 232.2 | 186.6 .. 256 (clipped to the two points) | ahead from here up |

##### unoptimized against tcp_framed, point by point

| outstanding | unoptimized median | tcp_framed median | ratio | noise bound | relation |
| --- | --- | --- | --- | --- | --- |
| 1 | 2623.26 | 13634.9 | 0.192 | 4 % (measured, class reqresp) | behind |
| 16 | 33815.2 | 69239.1 | 0.488 | 4 % (measured, class reqresp) | behind |
| 64 | 81806.2 | 86734.4 | 0.943 | 4 % (measured, class reqresp) | behind |
| 256 | 129589 | 94012.2 | 1.378 | 4 % (measured, class reqresp) | ahead |

##### unoptimized against udp_mmsg, point by point

| outstanding | unoptimized median | udp_mmsg median | ratio | noise bound | relation |
| --- | --- | --- | --- | --- | --- |
| 1 | 2623.26 | 14415.2 | 0.182 | 4 % (measured, class reqresp) | behind |
| 16 | 33815.2 | 86750.1 | 0.390 | 4 % (measured, class reqresp) | behind |
| 64 | 81806.2 | 116316 | 0.703 | 4 % (measured, class reqresp) | behind |
| 256 | 129589 | 124706 | 1.039 | 4 % (measured, class reqresp) | within noise |

#### `msgsize_bulk`

The varied parameter (`size`) has values that are not numbers: no crossover is computed.
