# F-007 — Peers are never removed and are created by any packet

**Where.** `get_or_create_peer` is called from `handle_data_msg` and
`handle_confirm_msg`, i.e. also for heartbeats; `heartbeat_timeout` is declared
and unused; no eviction. `add_pending_confirmations` calls `exit(1)` above
1,000,000 pending confirmations.

**Consequence.** Unbounded peer table; a stray packet creates a peer that then
heartbeats forever (former `TODO.md`: "how to drop connection?", now O-004). Bounded-resource goal
G11 unmet. Session restart is not addressed (O-004).

**Status: confirmed.** Output of `tools/witnesses/F-007/run.sh` (also `expected.txt`):

```
peers created by 20 heartbeat-shaped datagrams: 20
peers still listed 11 s after the senders went silent: 20
silent peer still receives heartbeats (at least 5 in a second): yes
receiver prints 'Confirmations not trimming' and dies: yes
how it dies: exit(1) runs the destructor of a joinable std::thread -> terminate called (SIGABRT)
```

Both effects hold: a heartbeat-shaped datagram creates a peer, and peers
survive the declared 10 s heartbeat timeout (the silent socket receives about
10 heartbeats per second indefinitely). The limit of 1,000,000 pending
confirmations prints the error and ends the process in `abort()`: `exit(1)` runs
static destructors, one of which is a joinable `std::thread`. Kind: design
limit (resource bound unmet; the abort is the symptom of the missing
disconnect path).

## Disposition (P1-S6)

Partly fixed: an unpinned, unblacklisted peer silent for `peer_heartbeat_timeout` with no state held is evicted (`on_peer_evicted`, counter `peers_evicted`), and malformed datagrams no longer create peers. Still open: any well-formed datagram from a new address creates a peer, and a restarted peer is not recognised as new (no session ids).
