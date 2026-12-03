# F-036 — the baselines' responders number their responses in one sequence for all requesters: with two or more requesters every verdict of the requesters' `unique_delivery` and the responder's `loss_accounting` fails

**Kind:** bug (benchmark process: the baselines `tcp_framed` and `udp_mmsg` of `tools/bench`; not the library). **Status:** fixed in P4-S5, regression ([regressions.md](regressions.md)); witness `tools/witnesses/F-036`; found by P4-S5 (`reqresp_fairness_overload`, the framed TCP rows).

Two faults, one cause: the responder of the baselines is written for one requester. It keeps one response counter for the process (`resp_seq_` in `tools/bench/tcp_framed.cc` and
`tools/bench/udp_mmsg.cc`). With one requester that is the stream the requester's verifier expects (1, 2, 3 ...). With N requesters on the one responder
each requester receives only the responses to its own requests, so it sees the numbers of the one sequence with gaps: its verdict `unique_delivery` fails
("852 901 messages missing" of 569 895 received, N = 2) and the responder's `loss_accounting` fails ("569 895 messages given up by the library"). Every request
was answered and every response arrived: the rates are real, the verdicts are false. The rows of every N:1 request/response sweep that has `tcp_framed` or `udp_mmsg` (`reqresp_incast`, `reqresp_fairness_overload`, `reqresp_topology`) are therefore ineligible
and the runner's calibration runs (which do not judge) are the only numbers a table could use. The library's N:1 rows are not affected (every verdict holds).

It also applied the reports of its requesters one over the other (`account::apply_report` replaced what the previous report had confirmed), so the responder's
`loss_accounting` failed for the same runs: the confirmation of its responses was the last requester's share only.

```
$ tools/witnesses/F-036/run.sh
req1 unique_delivery failed: yes
req2 unique_delivery failed: yes
resp loss_accounting failed: yes
```

**Not affected.** Every row with one requester (S2 to S5's closed-loop and open-loop rows: one connection, one counter) and one-way rows.

**Fix (P4-S5).** One response counter per connection (`tcp_framed`) and per requester address (`udp_mmsg`); `account::apply_report` keeps the report of each peer and adds them, and a responder waits
for one report from each expected source (`tools/bench/bench_common.cc`). The regression test runs both baselines with two requesters and holds every verdict of all three processes
(`two_requesters` in `tests/bench/run_bench_tests.py`: 12 checks failed before the change, none after). The witness run after the fix:

```
$ tools/witnesses/F-036/run.sh
req1 unique_delivery failed: no
req2 unique_delivery failed: no
resp loss_accounting failed: no
```

A change of a baseline binary is not a change of the library: the library's rows are not re-taken. For one requester the code is the same computation (one counter per connection is the process's counter; the sum of
one report is the report), held by the unchanged single-requester checks of the same test; the framed-TCP and raw-UDP rows of S2 to S5 are single-requester.
