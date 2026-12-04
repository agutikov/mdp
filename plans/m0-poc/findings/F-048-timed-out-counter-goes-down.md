# F-048 — the baselines' responder with several requesters lets `messages_timed_out` go down: a requester's report is counted before the others'

**Kind:** bug (benchmark baselines `tcp_framed`, `udp_mmsg`). **Status:** confirmed (`tools/witnesses/F-048`), open: found by P4-S10 when the gate's ThreadSanitizer step failed the `bench` test (`tcp_framed two requesters r: row 4: counter messages_timed_out went down`), three of three reruns.

`account::apply_report` (`tools/bench/bench_common.cc`) sets `app_timed_out_ = app_sent_ - confirmed`, where `confirmed` sums what the reports received so far say. A responder with two requesters
sent responses to both; after the first requester's report the other's responses still count as unconfirmed, so the counter jumps to about half of the responses, and the second report takes it back to 0.
The final value is right (0) and no verdict fails; the series of statistics is wrong in between and the counter is not monotone, which `tests/check_stats_output.py` rejects. A fast build samples between the two reports rarely
(the `bench` test passes in the default and the ASan/UBSan builds); the ThreadSanitizer build, slower, does it every run. Introduced by the F-036 fix (7641146), which made the responder add the reports of its requesters.

```
$ tools/witnesses/F-048/run.sh        # the ThreadSanitizer build of tcp_framed (build/tsan)
responder counter messages_timed_out never goes down: no
responder counter messages_timed_out ends at 0: yes
```

Not fixed here (S10 is design only; the P4 numbers do not use this series). A fix is to count a requester that has not reported yet as pending, not as timed out, until every expected requester has reported (`report_applied`).
