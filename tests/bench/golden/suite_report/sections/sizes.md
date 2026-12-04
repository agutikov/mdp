# Message size, block size, MTU forms, classes

Label of every number: **orientation only, profile=balanced, governor=powersave**. Stage pages this section corresponds to: S3.

## Tables of the sweeps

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

## Readers over the runs

### extras-bulk

Not produced: not run: no sweep of msgsize_bulk_large, msgsize_bulk_8k, blocksize_bulk ran in this directory.

### extras-iops

Command: `python3 tools/bench/extras.py <DATA>/runs msgsize_iops --variants unoptimized`. Output: [derived/extras-iops.md](../derived/extras-iops.md).

##### `msgsize_iops` (class iops, varied `size`)

| size | variant | runs | msg/s | cpu ns / message | dgrams / message | conf B / message | retx | dup blocks | retx share | drops / message | pkts/s tx |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| 1KiB | unoptimized | 5 | 319034 | 11950 | - | - | - | - | - | - | - |
| 64B | unoptimized | 5 | 397181 | 11936 | - | - | - | - | - | - | - |

Also read here, printed once in the section that lists them first: [derived/crossovers.md](../derived/crossovers.md).
