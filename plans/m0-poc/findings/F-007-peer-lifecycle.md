# F-007 — Peers are never removed and are created by any packet

**Where.** `get_or_create_peer` is called from `handle_data_msg` and
`handle_confirm_msg`, i.e. also for heartbeats; `heartbeat_timeout` is declared
and unused; no eviction. `add_pending_confirmations` calls `exit(1)` above
1,000,000 pending confirmations.

**Consequence.** Unbounded peer table; a stray packet creates a peer that then
heartbeats forever (TODO.md: "how to drop connection?"). Bounded-resource goal
G11 unmet. Session restart is not addressed (O-004).
