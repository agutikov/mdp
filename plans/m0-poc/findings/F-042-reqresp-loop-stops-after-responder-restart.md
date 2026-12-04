# F-042 — after the responder is killed and started again, the request/response requester never sends another request: its 64 open requests stay open

**Kind:** limitation (the test peer's request/response form; the library recovers). **Status:** confirmed (`tools/witnesses/F-042`), open: found by P4-S7 (`reqresp_peer_restart`, 15 of 15 runs); the cause is read from the code and the counters of one run, not established by a probe.

`reqresp_peer_restart` (4 KiB request/response, 64 open, the runner kills the responder with SIGKILL 11.4 s into the run and starts it again on its port after 0.5, 2 or 10 s; orientation only, profile `balanced`): the library
at the requester recognises the new run about 20 ms after the start (`peers_restarted` 1, warning "started a new run ... 64 message(s) to it ended without an answer"), and then **the loop does not move again**: no response completes, no request is
sent, to the end of the generation (18 s of a 30 s run at 0.5 s down, 8.6 s at 10 s down) and through the 30 s drain, which ends the run failed (exit status 1). 15 of 15 runs, every down time. The same restart with the one-way form
(`peer_restart_oneway`, 15 of 15 runs) is back at a tenth of its rate 49 to 193 ms after the responder is started again.

What the counters of a request/response run say (the first 0.5 s run): requests sent 373 548, responses received 373 420, requests ended by the restart 64 (`messages_peer_restarted`, `requests_timed_out`) and `rx_duplicates` 64: the new responder numbers its responses from 1 again, and 64 of them
reach the requester's verifier (the runner forgets the peer's history at `on_peer_restarted`, `src/peer/runner.cc:351`); a response that is not verified ok returns before the request is closed (`src/peer/runner.cc`, `on_message`: `if (v != verdict::ok) return;`), so the slot of that request stays occupied, and with all 64 slots
occupied the generator waits for one to free (`inflight_ >= outstanding_`) for ever. Consistent with it: sent minus answered is 128 = 64 + 64 in 12 of 15 runs (96, 112 and 120 in three). This is a reading of the code and the counters of that run, not a probe.
Not shown: that it is the order of the two events (a probe with a shortened sequence would show it); a probe with `--no-verify` on the requester completes no request at all, so it cannot separate the two.

```
$ tools/witnesses/F-042/run.sh
one-way: messages sent between 5.5 s and the end of the run: more than 100000
request/response: messages sent between 5.5 s and the end of the run: fewer than 100
```

**Consequence for P4.** The time to resume of the request/response form is not measurable with this peer: the rows of `reqresp_peer_restart` say "not within the run" (and are ineligible by construction, O-079); the library's own time to resume is the one-way row
(`peer_restart_oneway`, added in S7, O-114). Not changed: a peer that closes a request whose response is a duplicate, or one that times its requests out, is a change of `src/peer/` (P4 changes no code; Q-001).
