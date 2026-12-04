# Drift during the run and anomaly flags

Label of every number: **orientation only, profile=balanced, governor=powersave**. Stage pages this section corresponds to: none (a part of the suite's own report).

### drift-guard

Command: `python3 tools/bench/lib/suite_report.py drift <DATA>/drift/start <DATA>/drift/end`. Output: [derived/drift-guard.md](../derived/drift-guard.md).

### Drift guard

Rule: the reference point (`msgsize_iops`, variant `tcp_framed`) taken at the start of the suite and again at its end: per value, the median of the counted runs at the end over the median at the start, against the noise bound of the point's class (the measured bound of the directory). Beyond the bound: the machine drifted; within it: did not drift beyond the bound. Command: `python3 tools/bench/lib/suite_report.py drift <DATA>/drift/start <DATA>/drift/end`.

| value | start median | end median | end over start | bound | verdict |
| --- | --- | --- | --- | --- | --- |
| 64B | 602195 (3 runs) | 480562 (3 runs) | -20.2 % | 4 % (measured, class iops) | the machine drifted |
| 1KiB | 476478 (3 runs) | 481227 (3 runs) | +1.0 % | 4 % (measured, class iops) | did not drift beyond the bound |

Verdict: the machine drifted at 64B.

### anomaly-flags

Command: `python3 tools/bench/lib/suite_report.py flags <DATA>/runs`. Output: [derived/anomaly-flags.md](../derived/anomaly-flags.md).

### Anomaly flags and the runs left out

Rules: **bimodal**: a point of 4 or more counted repeats whose sorted values split, at the largest gap, into two clusters of at least 2 repeats each, further apart than the bound of the class (in the point's median) and each inside the bound itself (repeats in two places, not scattered). **spread**: the spread (range over median) of the counted repeats above the bound of the class, the point not bimodal. **left out**: every run that is in no median, with the reason the report gives. **build**: a point whose runs are of another build than most of the sweep's. The bound is the measured noise bound of the directory (a point listed there with its own bound uses it). A flag is a line with the row id (`sweep/variant/value`) and the evidence; whether it is a finding is a human step (the register). Command: `python3 tools/bench/lib/suite_report.py flags <DATA>/runs`.

#### Runs by sweep

| sweep | run folders | used | excluded | not run | damaged |
| --- | --- | --- | --- | --- | --- |
| cores_iops | 30 | 30 | 0 | 0 | 0 |
| msgsize_bulk | 15 | 15 | 0 | 0 | 0 |
| msgsize_iops | 30 | 30 | 0 | 0 | 0 |
| reqresp_cores | 30 | 30 | 0 | 0 | 0 |
| reqresp_outstanding_mtu9000 | 61 | 59 | 2 | 0 | 0 |

#### Bimodal points

* `reqresp_outstanding_mtu9000/tcp_framed/16`: bimodal: 6 repeats in two clusters, 3 around 55347.6 and 3 around 83194.3 (gap 39.6 % of the median, bound 4 %, measured, class reqresp)

#### Spread above the bound

None: no point has a spread above its bound.

#### Points of another build

* `msgsize_bulk/unoptimized/1MiB`: runs of build fedcba987654; most of the sweep's counted runs are of 0123456789ab

#### Runs left out of the numbers

* `reqresp_outstanding_mtu9000/udp_mmsg/64` run `udp_mmsg.outstanding=64.r5.cfde32886c`: excluded: dirty_tree: tracked files differ from commit 0123456789ab
* `reqresp_outstanding_mtu9000/unoptimized/16` run `unoptimized.outstanding=16.r3.dc4f75958a`: excluded: verdict_failed: integrity

#### Runs the suite set aside or could not clear of their flag

* still flagged after the retake, left out: item `reqresp_outstanding_mtu9000`: `reqresp_outstanding_mtu9000/udp_mmsg.outstanding=64.r5.cfde32886c` (dirty_tree)
* set aside and taken again (`aside/`): item `reqresp_outstanding_mtu9000`: `reqresp_outstanding_mtu9000/udp_mmsg.outstanding=64.r5.twin` (dirty_tree) -> `aside/reqresp_outstanding_mtu9000/flagged-twin.txt`
