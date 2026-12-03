# F-036 — the baselines' responders number their responses in one sequence for all requesters: with two or more requesters every verdict of the requesters' `unique_delivery` and the responder's `loss_accounting` fails

**Kind:** bug (benchmark process: the baselines `tcp_framed` and `udp_mmsg` of `tools/bench`; not the library). **Status:** confirmed
(`tools/witnesses/F-036`), open: found by P4-S5 (`reqresp_fairness_overload`, the framed TCP rows).

A request/response responder of the baselines keeps one response counter for the process (`resp_seq_` in `tools/bench/tcp_framed.cc` and
`tools/bench/udp_mmsg.cc`). With one requester that is the stream the requester's verifier expects (1, 2, 3 ...). With N requesters on the one responder
each requester receives only the responses to its own requests, so it sees the numbers of the one sequence with gaps: its verdict `unique_delivery` fails
("852 901 messages missing" of 569 895 received, N = 2) and the responder's `loss_accounting` fails ("569 895 messages given up by the library"). Every request
was answered and every response arrived: the rates are real, the verdicts are false. The rows of every N:1 request/response sweep that has `tcp_framed` or `udp_mmsg` (`reqresp_incast`, `reqresp_fairness_overload`, `reqresp_topology`) are therefore ineligible
and the runner's calibration runs (which do not judge) are the only numbers a table could use. The library's N:1 rows are not affected (every verdict holds).

```
$ tools/witnesses/F-036/run.sh
req1 unique_delivery failed: yes
req2 unique_delivery failed: yes
resp loss_accounting failed: yes
```

**Not affected.** Every row with one requester (S2 to S5's closed-loop and open-loop rows: one connection, one counter) and one-way rows.

**Fix (P4-S5).** One response counter per connection (`tcp_framed`) and per source address (`udp_mmsg`); the regression test runs both baselines with two requesters
(`tests/bench/run_bench_tests.py`). A change of a baseline binary is not a change of the library: the library's rows are not re-taken; the baselines' single-requester rows are the same
program for one requester (the counter of the one connection is the counter of the process).
