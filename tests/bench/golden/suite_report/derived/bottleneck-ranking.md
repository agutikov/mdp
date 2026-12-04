# bottleneck-ranking

label: orientation only, profile=balanced, governor=powersave

stages: S8
sections: profiles

the ranking rule of the bottleneck list as code: each probe pair's measured ratio, the primary workload's rows first; items without a probe pair are listed with the profile's own evidence and carry an annotation

command: `python3 tools/bench/lib/suite_report.py ranking <DATA>/profiles`

# Ranked bottlenecks

The rule: per probe pair the median over the takes of the base job and of the probe in the pair's metric; ratio = probe over base; factor = the larger of the ratio and its inverse. Rates rank before sizes; in the rates the pairs whose base job is a point of a request/response sweep (the primary workload) come first, then the factor, largest first; a bottleneck takes the best of its pairs. A job in no pair has no rank and is listed with its own evidence below. Metrics: data datagrams per second of the counter window (`window_rates.stat`), messages per second of the counter window (the receiving process's `msgs_per_s`), the largest resident size of the requester. Command: `python3 tools/bench/lib/suite_report.py ranking <DATA>/profiles` (`python3 tools/profile/profile.py rates <DATA>/profiles/<job>*` for the rates of a family).

No profile job in this directory: nothing to rank.
