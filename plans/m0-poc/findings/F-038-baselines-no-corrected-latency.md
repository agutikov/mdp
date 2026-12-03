# F-038 — the baselines' open-loop rows carry no latency from the intended send time and no schedule lag: a saturated baseline shows the latency of an idle one

**Kind:** limitation (measurement of baselines: `tcp_framed`, `udp_mmsg`, iperf2). **Status:** confirmed (`tools/witnesses/F-038`), open: found by P4-S5.

`mdp_peer` in open loop measures from the time a request was due (the schedule's), so a request that waited behind a saturated sender counts its wait; it also records the largest
delay behind the schedule and the sends that were late (`rtt_intended_*`, `schedule_lag_max_us`, `late_sends`). The two baselines pace their sends by the same schedule but record only the
round trip from the actual send time, and no lag: at 150 % of their rate the framed TCP's record has a corrected round trip count of 0 and a lag of 0 although it delivers 0.65 of what is offered;
its round trip (p50 0.43 ms at overload against 0.02 ms at 10 %) is the loop's own. iperf2 (one-way) has no latency at all. A latency-throughput curve of a baseline past its knee can therefore not be drawn from the
corrected latency; the library's curve has one, the baselines' knee is read from the achieved rate (the achieved over the offered) only.

```
$ tools/witnesses/F-038/run.sh
unoptimized: achieved below offered: yes; corrected round trips recorded: yes; schedule lag recorded: yes
tcp_framed: achieved below offered: yes; corrected round trips recorded: no; schedule lag recorded: no
```

**Consequence for P4.** S5's latency columns for the baselines are the send-time round trip, labelled so; the comparison with the library at and past the knee is of the achieved rate, not of the latency.
