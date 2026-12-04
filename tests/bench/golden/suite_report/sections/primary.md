# Primary workload: 4 KiB request/response

Label of every number: **orientation only, profile=balanced, governor=powersave**. Stage pages this section corresponds to: S3.

## Analysis (curated, written against the baseline build)

Note `reading`:

> The library is behind framed TCP at 1 to 64 open requests and ahead of it at 256. This paragraph is a stand-in for the curated reading of a page.

## Tables of the sweeps

### `reqresp_outstanding_mtu9000`

Class `reqresp`, varied parameter `outstanding`, primary metric `messages_per_s`; every cell is the median of the counted repeats (spread: range over median) read from `tables/reqresp_outstanding_mtu9000.csv`. Re-take: `python3 tools/bench/run.py reqresp_outstanding_mtu9000 --runs-dir <DATA>/runs`, then `python3 tools/bench/report.py <DATA>/runs --sweep reqresp_outstanding_mtu9000 --out <DATA>/report/tables --orientation`. Full page: [tables/reqresp_outstanding_mtu9000.md](../tables/reqresp_outstanding_mtu9000.md).

| outstanding | tcp_framed | udp_mmsg | unoptimized |
| --- | --- | --- | --- |
| 1 | 13634.9 (2.7%) | 14415.2 (3.0%) | 2623.26 (3.2%) |
| 16 | 69239.1 (41.0%) | 86750.1 (3.2%) | 33815.2 (1.9%) |
| 64 | 86734.4 (3.1%) | 116316 (3.0%) | 81806.2 (2.7%) |
| 256 | 94012.2 (3.8%) | 124706 (3.6%) | 129589 (2.4%) |

Ratio of each variant's median to `unoptimized` at the same value (`=` marks a ratio within the noise bound of the point, the larger of the class's and the listed points'; the bound is in `tables/reqresp_outstanding_mtu9000.compare.csv`):

| outstanding | tcp_framed | udp_mmsg |
| --- | --- | --- |
| 1 | 5.198 | 5.495 |
| 16 | 2.048 | 2.565 |
| 64 | 1.060 | 1.422 |
| 256 | 0.725 | 0.962 = |

Note `udp-at-16` (row `reqresp_outstanding_mtu9000/udp_mmsg/16`, primary_median 86750.1 when written):

> The datagram baseline reaches 87 thousand requests per second at 16 open.

Note `tcp-ratio-at-256` (row `reqresp_outstanding_mtu9000/tcp_framed/256`, ratio 0.725465 when written):

> Framed TCP is at 0.73 of the library with 256 open.

## Readers over the runs

### extras-primary

Command: `python3 tools/bench/extras.py <DATA>/runs reqresp_outstanding_mtu9000 --variants unoptimized`. Output: [derived/extras-primary.md](../derived/extras-primary.md).

##### `reqresp_outstanding_mtu9000` (class reqresp, varied `outstanding`)

| outstanding | variant | runs | req/s | rtt p50 us | rtt p99 us | rtt p99.9 us | cpu ns / request | dgrams / request | conf B / request | retx | dup blocks | retx share | drops / request |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| 1 | unoptimized | 5 | 2623.26 | 6099.3 | 9758.8 | 12808 | 36000 | - | - | - | - | - | - |
| 16 | unoptimized | 4 | 33815.2 | 473.16 | 757.06 | 993.64 | 36000 | - | - | - | - | - | - |
| 64 | unoptimized | 5 | 81806.2 | 195.58 | 312.93 | 410.73 | 36000 | - | - | - | - | - | - |
| 256 | unoptimized | 5 | 129589 | 123.47 | 197.55 | 259.28 | 36000 | - | - | - | - | - | - |

Also read here, printed once in the section that lists them first: [derived/crossovers.md](../derived/crossovers.md).
