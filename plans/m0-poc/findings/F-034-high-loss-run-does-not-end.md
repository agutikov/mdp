# F-034 — at 50 % loss and above the library's one-way run does not end (and one run in five at 25 %): no responder record, no number

**Kind:** limitation (the library as left by P1 and the peer's end-of-run rule; nothing is changed, R-9). **Status:** confirmed
(`tools/witnesses/F-034`), open: found by P4-S4 (`loss_wide`, `loss_wide_shim`).

One-way 1 KiB messages with the library's packet filter (each peer drops what it sends) or through `tools/udp_shim.py`, 10 s of load
(`tools/bench/sweeps/loss_wide.toml`). Up to 10 % loss every run ends. At 25 % one run of five does not (`loss_wide`) and at 50, 75 and 90 % none does, in either method (15 of 15 and 6 of 6): the runner stops them at its limit
(duration, drain and grace, 70 s) with `FAILED: timeout after 70 s ... still running: resp`. A run given 200 s of grace does not end either.

What the sender's own record says (`python3 tools/bench/unfinished.py runs loss_wide`, medians over the failed runs): at 50 % it sent
61 232 messages in its 10 s and 186 are still outstanding after its 30 s drain; at 75 % 12 422 sent and 1 419 outstanding; at 90 % 5 201 sent
and 3 012 outstanding. The sender exits after the drain (`mdp_peer: ... messages still outstanding after the drain; the drain did not
complete`); the responder was started with `--expect-sources 1` and no duration, and waits for the source's end, which does not come
(`src/peer/runner.cc`, the generation loop of a receiver ends on the time up, the sources complete, or an interrupt). The responder therefore
never writes its record, and the point has no verdict and no number: the report lists the runs as not run.

The messages sent in the 10 s are 61 000 to 71 000 at 25 and 50 %, in the range of `max_enqueued_packets` (65 536): the sender is held at
that span while its oldest messages wait for their retransmissions (protocol-goals W-1, W-2); the rate at 25 % is 160 to 680 messages a
second over a run of 27 to 39 s.

```
$ tools/witnesses/F-034/run.sh
FAILED: timeout after 70 s
the sender's drain ended with messages outstanding: yes
```

**What is not known.** Whether the responder's wait is the whole story (a bounded listen for the responder would end the run and give a
record whose verdicts fail, which is a number the report still would not use) or whether messages are given up by the library
(`messages_timed_out` is 0 in the sender's records: they are not). Where between 10 and 25 % the library stops finishing in the drain.

**Consequence for P4.** The loss curve of the library is read to 10 % (all repeats) and 25 % (the repeats that end); 50 to 90 % are "no number" for
the library. Framed TCP under the same loss is not run (no netem), so there is no crossover to read there.
