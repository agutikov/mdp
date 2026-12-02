# P1a-A3b — Incarnation in every confirmation (F-012 fix, O-024)

**Goal.** A restarted peer on the same address is recognised as a new run: its
ids are not dropped as stale, and it is never told that the old run's messages
were its own. Owner's ruling (session, O-024): put a peer incarnation
(pid + timestamp) into **every** confirmation; a confirmation with watermark 0
that carries a new incarnation means "connection restart", even when the old
record has not been evicted. No separate handshake packet type.

Runs after A4 (it changes the confirmation layout A4 fixes) and before A5.

## Design (the stage confirms details against the code and may refine them)

- **Value.** One 8-byte word, compared as an unsigned integer, 0 = none:
  `(start time in ms since the epoch << 22) | (pid & 0x3FFFFF)`. Time is in the
  high bits so ordering is by time; pid only separates two instances started in
  the same millisecond and helps logs. A different layout (two words) is allowed
  if the 8-byte one cannot be made unambiguous; say why in the stage report.
- **Where.** The confirmation payload becomes: watermark word, **incarnation
  word**, entries. Every confirmation datagram carries it, heartbeats included.
  Consequence: bitmap bytes = `block − 24`, so the largest message is
  `8 × (block − 24) × block` (7.8 / 127.2 / 510.5 MiB); the size model of A4 is
  amended (docs/protocol.md, config docs, tests, decision Q-007 amended).
- **Start of a run.** Before data, a new instance sends a confirmation with
  watermark 0 and its incarnation to a peer, and repeats it every
  `peer_heartbeat_delay` until it has heard anything from that peer. Data that
  overtakes it is dropped as stale and retransmitted; once the hello is seen it
  is accepted. A delay, never a wrong answer.
- **Receiver rule per endpoint record** (key stays the remote endpoint):
  unknown → X: adopt, no reset. Same: nothing. Higher: **restart** — retire the
  old record (its pending outgoing messages end with a new outcome
  `peer_restarted`; receiver state, confirmed/delivered entries, partial
  reassemblies dropped), create a fresh record, log a warning, count
  `peers_restarted`. Lower: ignore the datagram's incarnation and count it
  (`stale_incarnation`); data handling unchanged (stale-drop warning stays).
  A clock that stepped back makes a new run look older: behaviour falls back to
  today's, with the warning; documented.
- **Entries answer one incarnation.** Confirmation entries only count for the
  sender that the datagram's incarnation names as the answered run: a sender
  ignores entries from a datagram whose incarnation is not the one it knows for
  that peer (closes the false confirmation of F-012). If the answered run has to
  be named explicitly (the incarnation word describes the datagram's author, not
  whom it answers), the stage decides how; the false-confirmation witness is
  the acceptance test.
- **Explicit reset** (owner: "if the same application wants to reset counters,
  why not"): `context::reset_peer(endpoint)` mints a new, greater incarnation
  for that peer pair. Small; include it if it costs little, otherwise list it
  as an open item.

## Work

Witness first: `tools/witnesses/F-012` already exists; it keeps its expected
output until the fix commit changes it. Then the change: wire (docs/protocol.md,
`../p1-refactor/wire-changes.md`), library, `mdp_peer` summary fields for the
new counters, generated docs/schemas, tests:

- loopback restart scenarios (owner load: second run at full rate works at once;
  short run after a long one reports exactly what was delivered);
- unit tests with the packet filter: hello lost, hello reordered after data,
  late hello of the old run ignored, same incarnation repeated, lower
  incarnation, restart while messages are pending in both directions, restart of
  the receiver instead of the sender;
- invariance: delivered set identical with and without a restart in the
  middle for messages sent after it; no duplicate delivery across a restart;
- size grid of A4 re-checked at the new maximum (exactly fits, one block more).

## Exit criteria

Gate + heavy green; F-012 moved to `regressions.md` in the fixing commit with
its witness in the corpus; O-024 recorded as a decision (Q-…); the A4 size table
and Q-007 amended consistently.

## Result

Decision: [Q-008](../../decisions/Q-008-incarnation.md). Refinements of the design above:

- **Value** is 56 bits, not 64: `(ms << 14) | (pid & 0x3FFF)`. The run a confirmation
  answers travels in the id field of its header (56 bits, unused before), which
  answers the brief's open question without a second payload word, so the payload
  grows by exactly one word and the size model is `block - 24`.
- **Largest message** `8 * (block - 24) * block` = 8 192 000 / 133 431 296 /
  535 298 048 bytes (7.8 / 127.2 / 510.5 MiB); A4's table, `docs/protocol.md`,
  config docs, tests, Q-007 and the fragmentation note are amended.
- **Restart in place**: the peer record, its id, pin and counters stay (the
  application's peer id and `connect()` survive a restart); message ids to the peer
  continue, so no id is ever reused toward a run that may have seen it; the new
  per-peer callback `config::on_peer_restarted` tells the application that per-peer
  state of its own is stale (`mdp_peer` forgets the source of the peer).
  Messages the application still holds from the old run are not confirmed as
  delivered to the new run (a run number travels with them).
- **Messages wait for the answer.** The brief let data overtake the hello and be
  "dropped as stale"; an id above the old watermark would instead be delivered into
  the old state and again after the restart. So no data is sent to a peer before it
  answered the instance's incarnation (hello = the heartbeat, immediately on a new
  record and every `peer_heartbeat_delay`); a queued message that waits as long as a
  sent one needs to run out of retransmissions ends as `timeout`, never sent.
  Visible change: messages to a peer that has not answered stay `queued`, and no data
  (so no retransmission) goes out to a silent address; tests that relied on
  retransmission to a dead peer use a live peer that drops the data.
- **A smaller incarnation** drops the whole datagram (`stale_incarnation`, warned);
  a confirmation answering another run is not believed (counted, debug log only).
- **Explicit reset** `context::reset_peer(endpoint)` is included (new, greater
  incarnation for the pair; both sides drop the old run); `context::incarnation()`
  exposes the instance's value.
- New: event and state `peer_restarted`, counters `peers_restarted`,
  `messages_peer_restarted`, `stale_incarnation` (stats schema 7), `mdp_peer`
  summary field `tx_peer_restarted`.
- F-012 moved to `regressions.md`; witness `tools/witnesses/F-012` now expects the
  fixed behaviour (owner load: every message of the second run delivered and
  confirmed, no stale drop); corpus: `tests/test_restart.cc`.
- Open point of A4 (a blocks entry has no length field; the reader sizes it from the
  message it sent): untouched. The incarnation work does not interact with it except
  that the entries of a datagram that does not answer the reader's current run are
  not read at all, so a blocks entry is only ever sized against the run it answers.

