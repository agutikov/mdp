# F-012 — A second sender started against the same receiver drops to rate 0

**Reported by the owner (P1a input):** start `mdp_peer --listen 127.0.0.1:8882
--dest 127.0.0.1:8881 --rate max --size 1KiB` a second time (after the first
run ended) and the sending rate drops to 0.

**Status:** confirmed by witness `tools/witnesses/F-012` (current build; run `ninja -C build` first). Disposition below.

**Hypothesis (to confirm or refute by witness, not assumed).** The receiver
still holds state for the old incarnation of 127.0.0.1:8882 (its watermark
`pccmid`, the pending-confirmation set). The new process restarts ids at 1, so the
receiver classes every datagram as *stale* (id ≤ watermark) and drops it — the
documented "restarted peer is not told apart" limitation (no session ids;
ledger O-004). Alternative causes to rule out: the sender's id-span limit
(`max_enqueued_packets`) with an old peer still unconfirmed; idle eviction not
yet run; receiver delivery queue full; socket buffer state.

**Witness to build.** Receiver stays up; run sender A to completion, then
sender B on the same address; record `duplicates_dropped`/stale counters,
watermarks and delivered count per run; repeat with B on a different port and
after the receiver's `peer_heartbeat_timeout`.

**Disposition.** Needs an owner ruling because the fix candidates (session id
in the header, or incarnation detection by watermark regress) change the
protocol (Q-001, R-7) — see ledger O-024.

## Witness result (P1a-A3)

`tools/witnesses/F-012/run.sh` (expected output `expected.txt`), one receiver
that stays up, sender A to completion, then sender B on A's address:

| Case | Observed |
| --- | --- |
| owner load (A 150000 messages, B closed loop 2 s) | B sends its first window of 4096 messages, none confirmed, rate 0; receiver delivers none of B and counts `stale_dropped` |
| same address, B 10 messages after A 20000 | receiver delivers none of B (`stale_dropped`), yet B reports all 10 confirmed and delivered-confirmed |
| B on another port | all delivered, no stale drops |
| same address after `peer_heartbeat_timeout` (2 s) | receiver evicted the idle peer, all delivered |

The hypothesis holds: B's ids restart at 1, at or below the receiver's
watermark for that address, so the receiver drops them as stale without a
confirmation (rate 0 when A sent more than B's window). The alternative causes
are ruled out by the other rows (id-span limit, queue gauges and socket state
show nothing; the other port and the post-eviction run are fine).

A second, worse effect of the same cause: the receiver keeps repeating
confirmation entries for A's ids (until A's final watermark arrives, which never
does), and B's sender window accepts them as confirmations of its own ids 1..N.
B then reports messages confirmed and delivered that the receiver dropped. This
is a wrong answer (delivery claimed, not made) that only a session/incarnation
identity removes.

## Disposition (P1a-A3)

Not a plain bug: the cause is the documented missing session identity. Under
the default of ledger O-024 the limitation stays; no protocol change in M0.
Done: witness; a rate-limited warning (1st, 16th, 256th ... stale drop per
peer: "dropped N stale datagrams from X: peer restarted?", `tests/test_logging.cc`);
the limitation, the false-confirmation effect and the remedies (new address,
or wait for eviction; pinning does not help) in `include/mdp/context.h` and the
README; options (a)/(b)/(c) with worked sequences in
`../open_questions/session-restart.md`. Waiting for the owner: O-024, the
incarnation id (proposed for M1), which is the only remedy for the false
confirmation.
