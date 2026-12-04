# crossovers

label: orientation only, profile=balanced, governor=powersave

stages: S2, S3, S6
sections: ceilings, primary, sizes, scale

where the library's curve crosses a baseline's, interpolated between the two points around the crossing, with the interval the two noise bounds allow

command: `python3 tools/bench/lib/suite_report.py crossovers <DATA>/runs --sweeps msgsize_iops,reqresp_outstanding_mtu9000,msgsize_bulk`

# Crossover points

Rule: for a sweep whose varied parameter is a number, the library variant against each other variant with counted medians at two or more values in common: the difference of the primary medians, library minus other, at the values in order. Where its sign changes between two neighbouring values the crossing is interpolated linearly between those two points, $x^* = x_i + (x_{i+1} - x_i) \, d_i / (d_i - d_{i+1})$ (the difference $d$ at the two points). The interval is what the noise bounds allow: each point's medians may each be off by the point's bound (the larger bound of the two sides: the class's, or a listed point's own), so the crossing is interpolated again with the library's curve raised and the other lowered by the bound, and with the library's lowered and the other raised; the interval is the span of the three crossings, clipped to the two points around the crossing (the data say nothing between them). No sign change: `no crossing in the range`, with who is ahead. A ratio within the bound of its point is `within noise` there. Command: `python3 tools/bench/lib/suite_report.py crossovers <DATA>/runs`; the medians are those of `tables/<sweep>.csv`.

## `msgsize_iops`

The varied parameter (`size`) has values that are not numbers: no crossover is computed.

## `reqresp_outstanding_mtu9000`

Class `reqresp`, primary metric `messages_per_s`, parameter `outstanding`.

| pair | where | crossing at (outstanding) | interval the noise bounds allow | what it means |
| --- | --- | --- | --- | --- |
| unoptimized against tcp_framed | between 64 and 256 | 87.36 | 64 .. 122.5 (clipped to the two points) | ahead from here up |
| unoptimized against udp_mmsg | between 64 and 256 | 232.2 | 186.6 .. 256 (clipped to the two points) | ahead from here up |

### unoptimized against tcp_framed, point by point

| outstanding | unoptimized median | tcp_framed median | ratio | noise bound | relation |
| --- | --- | --- | --- | --- | --- |
| 1 | 2623.26 | 13634.9 | 0.192 | 4 % (measured, class reqresp) | behind |
| 16 | 33815.2 | 69239.1 | 0.488 | 4 % (measured, class reqresp) | behind |
| 64 | 81806.2 | 86734.4 | 0.943 | 4 % (measured, class reqresp) | behind |
| 256 | 129589 | 94012.2 | 1.378 | 4 % (measured, class reqresp) | ahead |

### unoptimized against udp_mmsg, point by point

| outstanding | unoptimized median | udp_mmsg median | ratio | noise bound | relation |
| --- | --- | --- | --- | --- | --- |
| 1 | 2623.26 | 14415.2 | 0.182 | 4 % (measured, class reqresp) | behind |
| 16 | 33815.2 | 86750.1 | 0.390 | 4 % (measured, class reqresp) | behind |
| 64 | 81806.2 | 116316 | 0.703 | 4 % (measured, class reqresp) | behind |
| 256 | 129589 | 124706 | 1.039 | 4 % (measured, class reqresp) | within noise |

## `msgsize_bulk`

The varied parameter (`size`) has values that are not numbers: no crossover is computed.
