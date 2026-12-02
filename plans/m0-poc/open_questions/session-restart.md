# Restarted peer on the same address (F-012, ledger O-004, O-024)

Cause (witness `tools/witnesses/F-012`): ids carry no incarnation. The receiver
keeps, per address, a watermark W (everything at or below it was handled and
may be forgotten) and a set of ids it confirmed above W. A new run of the
sender on the same address starts at id 1.

## What happens today

Receiver R has A's run: ids 1..N handled, W = N (or W lags, with entries above).
B (same address) sends 1, 2, 3.

| Step | Datagram | R's action | B sees |
| --- | --- | --- | --- |
| 1 | B -> R data id 1 | 1 <= W: stale, dropped, no confirmation, `stale_dropped`++ | nothing |
| 2 | R -> B confirmation, entries `received(1..N)` still repeated for A's run | | entry for id 1 matches B's pending id 1: confirmed (never delivered) |
| 3 | B -> R retransmits ids not confirmed | stale again | window fills, rate 0 if no entries cover it |

Two outcomes: rate 0 (nothing confirms B's window; B retransmits then times
out) and a false confirmation (step 2). After `peer_heartbeat_timeout` of
silence and once R holds nothing for the old run, R evicts the peer and B is a
new peer (id 1 fresh): works. A different port is a different peer: works.

## Options

(a) Idle eviction only (today). Visible in counters and logs: `stale_dropped`,
`peers_evicted`, warning "dropped N stale datagrams from X: peer restarted?".
Does not remove the false confirmation window.

(b) Incarnation id in the header (protocol change, so the owner's word, R-7):
every datagram carries a 32-bit random incarnation chosen at start.

| Step | Datagram | R's action |
| --- | --- | --- |
| 1 | B(inc 7) -> R data id 1 | R's record for the address has inc 3 != 7: reset (watermark 0, confirmed set cleared), event `peer_restarted`, accept id 1 |
| 2 | R -> B confirmation | carries R's incarnation and the sender's incarnation it answers: B ignores entries for another incarnation, so A's leftover entries are not taken |
| 3 | A late datagram with inc 3 | dropped, counted |

Cost: header grows (wire change, `docs/protocol.md`), a restart resets state
the receiver may still owe to the old run.

(c) Receiver-side heuristic: ids restart far below W with no pending state and
a sender silent for a while. Cannot be sure: a late retransmission of a message
the sender gave up looks the same (O-026). Would have to warn and claim nothing;
it cannot stop B accepting A's leftover confirmation entries, so it does not fix
the false confirmation.

## Disposition

Default taken (O-024): (a) with the cause made visible; (b) is proposed for M1
(`roadmap.md`) and waits for the owner. Nothing in (b) or (c) is built.


## Owner's ruling

Option (b) in this shape: an incarnation word (pid + start timestamp, ordered by time) in every confirmation, a watermark-0 confirmation as the hello, restart = a higher incarnation for the same endpoint, even before eviction; no separate handshake packet. Stage: [P1a-A3b](../p1a-refinements/a3b-incarnation.md).
