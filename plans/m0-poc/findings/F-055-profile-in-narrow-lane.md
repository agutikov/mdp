# F-055 — a profile job in a lane narrower than its CPU budget cannot start: exit 2

**Kind:** bug (benchmark process: `--jobs` lanes). **Status:** found in the owner's quick pass (`runs/suite-unoptimized-d28cab4e9a9c-quick-par4-1`: `profile-oneway_senders16`, `profile-oneway_senders16_delivered1`, then `profile-reassembly_bound_1mib` after its first attempt), fixed, regression ([regressions.md](regressions.md)).

R-33 says an item that needs more cores than its lane has runs in the lane anyway, its processes sharing the lane's CPUs. The suite's runner does (`run.py --parallel N`: `hostenv.choose_cpus(..., overcommit=True)`), the profile tool does
not: `profile.py` calls `choose_cpus(n)` without it, so a job with a budget of 8 in a lane of 6 CPUs stops with `profile: oneway_senders16: only 6 CPUs are available to the runner, the CPU budget is 8` (exit 2). The suite ran it twice,
then took it again alone (`retaken_alone`), as designed, but the item was never meant to fail in a lane.

```
$ tools/witnesses/F-055/run.sh
6 CPUs, profile.py run oneway_senders16 --dry-run (no flag): profile: oneway_senders16: only 6 CPUs are available to the runner, the CPU budget is 8
6 CPUs, profile.py run oneway_senders16 --dry-run --parallel 4: usage: profile.py [-h] {list,check,rates,render,run} ...
```

Fixed: `profile.py run` takes `--parallel N` (only with `--smoke`, as the runner's is only with `--quick`), the suite gives it to a profile job taken in a lane, and the job then uses the lane whole and notes it in `summary.txt` and `profile.json`; the witness's expected output records the fixed behaviour. Items that are retaken alone after a failure in a lane are now only failures that sharing the lane's CPUs can cause.
