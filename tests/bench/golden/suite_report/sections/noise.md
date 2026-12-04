# Noise bound

Label of every number: **orientation only, profile=balanced, governor=powersave**. Stage pages this section corresponds to: S1.

## The noise bound

derived from take A (this directory's runs of the four reference sweeps), take B and the confirming take C

Command: `python3 tools/bench/noise.py <DATA>/runs <DATA>/noise/take-b --sweeps msgsize_iops,msgsize_bulk,cores_iops,reqresp_cores --confirm <DATA>/noise/take-c --out <DATA>/report/noise.json --state 'orientation only, profile=balanced, governor=powersave' --source 'python3 tools/bench/suite.py report <DATA>'`. File: [noise.json](../noise.json). State of the takes: orientation only, profile=balanced, governor=powersave.

| class | bound | points | spread p95 | drift p95 | drifts |
| --- | --- | --- | --- | --- | --- |
| reqresp | 4 % | 12 | 3.65 % | 2.43 % | 6 |
| iops | 4 % | 24 | 3.42 % | 2.18 % | 12 |
| bulk | 4 % | 6 | 3.07 % | 1.98 % | 3 |

Confirmation (1 take): 21 of 21 shared points within their bound.

Method: Spread of a point = (largest - smallest) / median of its repeats in one take (at least 3 counted repeats); drift of a point = the absolute difference of its median in a later take from its median in the first, over the first. Class bound = the larger of the nearest-rank 95th percentiles of the class's spreads (every take) and drifts, rounded up to a whole percent; a point whose spread or drift is above it is listed with its own bound (the largest of them, rounded up). Two medians of one point differ by less than the bound unless the point is listed: that is the smallest difference the reports call a difference. The confirmation compares the medians of takes that did not enter the bound with the first take's. See tools/bench/noise.py.
