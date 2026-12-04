# noise-bound

label: orientation only, profile=balanced, governor=powersave

stages: S1
sections: noise

take A is the suite's own runs of the four sweeps (`--sweeps` restricts the reference take to them: a new flag of the reader); the bound is then used by every `within noise`

command: `python3 tools/bench/noise.py <DATA>/runs <DATA>/noise/take-b --sweeps msgsize_iops,msgsize_bulk,cores_iops,reqresp_cores --confirm <DATA>/noise/take-c --out <DATA>/report/noise.json --state 'orientation only, profile=balanced, governor=powersave' --source 'python3 tools/bench/suite.py report <DATA>'`


