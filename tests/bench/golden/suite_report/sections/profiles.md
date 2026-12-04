# Profiles and ranked bottlenecks

Label of every number: **orientation only, profile=balanced, governor=powersave**. Stage pages this section corresponds to: S8.

### profile-rates

Not produced: not run: no profile job in this directory.

### profile-pictures

Not produced: not run: no profile job in this directory.

### bottleneck-ranking

Command: `python3 tools/bench/lib/suite_report.py ranking <DATA>/profiles`. Output: [derived/bottleneck-ranking.md](../derived/bottleneck-ranking.md).

### Ranked bottlenecks

The rule: per probe pair the median over the takes of the base job and of the probe in the pair's metric; ratio = probe over base; factor = the larger of the ratio and its inverse. Rates rank before sizes; in the rates the pairs whose base job is a point of a request/response sweep (the primary workload) come first, then the factor, largest first; a bottleneck takes the best of its pairs. A job in no pair has no rank and is listed with its own evidence below. Metrics: data datagrams per second of the counter window (`window_rates.stat`), messages per second of the counter window (the receiving process's `msgs_per_s`), the largest resident size of the requester. Command: `python3 tools/bench/lib/suite_report.py ranking <DATA>/profiles` (`python3 tools/profile/profile.py rates <DATA>/profiles/<job>*` for the rates of a family).

No profile job in this directory: nothing to rank.

No sweep of this section ran in this directory (the not-run list says why).

## Readers over the runs

### profile-rates

Not produced: not run: no profile job in this directory.

### profile-pictures

Not produced: not run: no profile job in this directory.

### bottleneck-ranking

Command: `python3 tools/bench/lib/suite_report.py ranking <DATA>/profiles`. Output: [derived/bottleneck-ranking.md](../derived/bottleneck-ranking.md).

### Ranked bottlenecks

The rule: per probe pair the median over the takes of the base job and of the probe in the pair's metric; ratio = probe over base; factor = the larger of the ratio and its inverse. Rates rank before sizes; in the rates the pairs whose base job is a point of a request/response sweep (the primary workload) come first, then the factor, largest first; a bottleneck takes the best of its pairs. A job in no pair has no rank and is listed with its own evidence below. Metrics: data datagrams per second of the counter window (`window_rates.stat`), messages per second of the counter window (the receiving process's `msgs_per_s`), the largest resident size of the requester. Command: `python3 tools/bench/lib/suite_report.py ranking <DATA>/profiles` (`python3 tools/profile/profile.py rates <DATA>/profiles/<job>*` for the rates of a family).

No profile job in this directory: nothing to rank.
