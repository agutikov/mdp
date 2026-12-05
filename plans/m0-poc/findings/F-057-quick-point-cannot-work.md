# F-057 — three quick points cannot give a record in the quick window

**Kind:** bug (benchmark process: the quick point is the middle value, chosen without asking whether it can run in 1 s). **Status:** found in the owner's quick pass, fixed, regression ([regressions.md](regressions.md)).

The quick scale takes one point of every sweep entry: the middle of the values it selects (`suite_manifest.quick_only`), 1 s of load with 0.5 s of warm-up. Three entries have a middle point that cannot work there:

* `reqresp_outage` at outage 2 s: everything the requester sends is dropped for 2 s from its first datagram, so in a window of 1 s no request completes. The run is complete, its record has a load source with a rate of 0, and the report reads it as damaged
  (`no load source with a rate in the record`: F-058); at the full scale the window is 20 s.
* `topology_iops-baselines` at N:1 and `peers_iops-udp_mmsg` at 2 senders: raw UDP one-way from several unpaced senders, F-040. The receiver waits for an end marker the kernel dropped and the run ends at its limit (`timeout after 61 s ... still running: resp`,
  twice in a row, alone: 5 of 5 failed at N:1 in P4-S6; 4 of 5 completed at 2 senders). In the owner's pass `topology_iops-baselines` failed (2 attempts, in a lane and again alone), `peers_iops-udp_mmsg` failed in a lane and passed alone.

```
$ tools/witnesses/F-057/run.sh
quick window 1 s, warm-up 0.5 s
reqresp_outage           quick: value=2 repeat=1
topology_iops-baselines  quick: variant=tcp_framed,udp_mmsg value=N:1 repeat=1
peers_iops-udp_mmsg      quick: variant=udp_mmsg value=2 repeat=1
```

A quick point that cannot work is a documented `quick_only` of the manifest entry, not a failed item (R-33).

Fixed: `quick_only` in the manifest for the three entries (outage 0.5 s, one sender, 1:1); every other entry keeps the middle value (a test holds both). F-040 itself stays open.
