# F-056 — the profile job gives its processes `duration + 30 s`, the peers give themselves a drain of 30 s: a slow drain is a timeout

**Kind:** bug (benchmark process). **Status:** found in the owner's quick pass (`profile-oneway_senders16_nohist`: `timeout after 36.5 s (duration, drain and grace): still running: resp, req11, req14, req15` in two attempts; `profile-reassembly_bound_1mib`: `timeout after 38.5 s`), fixed, regression ([regressions.md](regressions.md)).

`profile.py` ends a run that is still going `duration + 30 s` after its start (`_grace=30`; the sweeps' runner has 60). The peers wait for their outstanding messages for `--drain-timeout` (30 s by default) after the load stopped, and with 16 one-way senders on 8 CPUs the drain takes
anything from 1 s to the whole timeout (six repeats of `profile.py run oneway_senders16_nohist --smoke` alone: drains of the senders from 0.7 s to 20 s, runs of 42 to 80 s; in the owner's pass the processes were still draining at the limit twice in a row). A drain that
runs to the peer's own timeout cannot end before the limit that is the same 30 s from a slightly earlier start: the job fails although the peers behave as designed (what the drain is, and why it is long under overload, is F-041's side).

```
$ tools/witnesses/F-056/run.sh
peer drain timeout 30 s; profile job grace 30 s: the job gives up before a peer that drains to its timeout can end
```

Fixed: `profile.GRACE_S` is 60 s (the runner's `--grace`), for the job's run, its calibration and its counted passes; a test holds it above the peers' drain timeout read from the source. The drain of 16 senders under overload (1 s to the whole timeout) is F-041's side and is not changed.
