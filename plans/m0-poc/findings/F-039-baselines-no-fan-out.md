# F-039 — the two baselines take one destination: the 1:N and N:N topology rows have no baseline

**Kind:** limitation (measurement of baselines: `tcp_framed`, `udp_mmsg`). **Status:** confirmed (`tools/witnesses/F-039`), open: found by P4-S6.

`tcp_framed` and `udp_mmsg` refuse a second `--dest` ("a baseline talks to one peer (one connection per pair)", exit status 2). The topology sweeps' plans give a requester one `--dest` per responder
(1:N: one requester, N responders; N:N: every requester to every responder), so every such run of the baselines fails at the argument check, before any traffic: `reqresp_topology` for `tcp_framed`
(1:N and N:N, 5 repeats each, all failed) and `topology_iops` for `tcp_framed` and `udp_mmsg`. The N:1 and 1:1 rows have baselines; 1:N and N:N have only the library's. The comparison "framed TCP with the same number of connections"
exists for 1:1 and N:1 only; for N:N the library has N x N peers per requester set and a baseline would need N requesters per responder pair, which the programs cannot do in one process.

```
$ tools/witnesses/F-039/run.sh
tcp_framed: exit status 2: tcp_framed: one --dest: a baseline talks to one peer (one connection per pair)
udp_mmsg: exit status 2: udp_mmsg: one --dest: a baseline talks to one peer (one connection per pair)
```

**Consequence for P4.** S6 takes the 1:N and N:N rows for the library alone and lists the baselines' as not run; the baselines' scaling is read from N:1 (`reqresp_incast`, `peers_iops`). Not changed: a baseline that fans out is a change of `tools/bench/` and of the plan's meaning of N:N (owner's choice).
