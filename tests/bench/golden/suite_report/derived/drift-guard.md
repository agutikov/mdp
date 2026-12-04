# drift-guard

label: orientation only, profile=balanced, governor=powersave

stages: -
sections: drift

median of each reference point at the end against the start, in the noise bound of its class

command: `python3 tools/bench/lib/suite_report.py drift <DATA>/drift/start <DATA>/drift/end`

# Drift guard

Rule: the reference point (`msgsize_iops`, variant `tcp_framed`) taken at the start of the suite and again at its end: per value, the median of the counted runs at the end over the median at the start, against the noise bound of the point's class (the measured bound of the directory). Beyond the bound: the machine drifted; within it: did not drift beyond the bound. Command: `python3 tools/bench/lib/suite_report.py drift <DATA>/drift/start <DATA>/drift/end`.

| value | start median | end median | end over start | bound | verdict |
| --- | --- | --- | --- | --- | --- |
| 64B | 602195 (3 runs) | 480562 (3 runs) | -20.2 % | 4 % (measured, class iops) | the machine drifted |
| 1KiB | 476478 (3 runs) | 481227 (3 runs) | +1.0 % | 4 % (measured, class iops) | did not drift beyond the bound |

Verdict: the machine drifted at 64B.
