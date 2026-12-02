# Q-008 — Incarnation of a run in every confirmation

**Decision.** The owner's ruling for O-024 (F-012), in the owner's words: put a
peer incarnation (pid + start timestamp) into **every** confirmation; "a
confirmation with watermark 0 that carries a new incarnation means connection
restart, even when the old record has not been evicted"; "no separate handshake
packet type"; explicit reset: "if the same application wants to reset counters,
why not". As built:

- **Value.** One 8-byte word, compared as an unsigned integer, never 0, ordered
  by start time: `(start time in ms since the epoch << 14) | (pid & 0x3FFF)`,
  56 bits. The owner's layout gave the pid 22 bits and the word 64; the header
  id field of a confirmation (56 bits, unused) carries the run answered, so the
  value is 56 bits wide and the pid keeps 14 (it only separates two runs that
  start in the same millisecond, and helps logs). Two words were not needed.
- **Where.** A confirmation is: watermark word, **incarnation word**, entries.
  Heartbeats carry it too, so bitmap bytes = `block - 24` and the largest
  message is `8 * (block - 24) * block` = 8 192 000 / 133 431 296 /
  535 298 048 bytes (7.8 / 127.2 / 510.5 MiB). Q-007 is amended accordingly.
- **Entries answer one run.** The header id field of a confirmation names the
  incarnation of the receiver's run that the sender answers (0: none known). The
  watermark and the entries of a confirmation count only when it answers the
  receiver's current run; the incarnation word alone describes the sender. This
  closes the false confirmation of F-012 (entries still repeated for the old
  run) without a third word.
- **Restart rule per endpoint** (the key stays the remote endpoint): no
  incarnation known: adopt, nothing restarts. Equal: nothing. Greater: the peer
  is a new run, at once, whatever the old record still holds: receiver state,
  confirmed and delivered entries and partial reassemblies are dropped, pending
  messages end with the new outcome `peer_restarted`, messages waiting for a
  delivered confirmation end with `delivery_timeout`, `peers_restarted` counts
  it, a warning is logged, `config::on_peer_restarted` is called. The record
  (peer id, pin, counters) stays and message ids to the peer continue, so that a
  survivor never reuses an id the restarted side may have seen. Smaller: the
  datagram is dropped whole and counted (`stale_incarnation`, warned); data
  handling is unchanged.
- **Start of a run.** The heartbeat is the hello: a peer record announces the
  instance's incarnation at once and every `peer_heartbeat_delay`, and replies at
  once to a confirmation from a run it did not know or that did not answer its
  own incarnation. **Messages wait in the queue until the peer has answered the
  instance's incarnation**, so data never overtakes the hello (data datagrams
  carry no incarnation, and an id above the old watermark would be taken into the
  old run's state: a duplicate after the restart). A queued message that has
  waited as long as a sent one needs to run out of retransmissions ends as
  `timeout`, never sent.
- **Explicit reset.** `context::reset_peer(endpoint)` announces a new, greater
  incarnation to one peer and drops the state of the old run on both sides.

**Why.** Owner ruling O-024; witness `tools/witnesses/F-012`.

**Applies to.** `wire::encode_confirmation`, `wire::parse`, `mdp_peer::observe`,
`mdp_peer::collect_tx`, `handle_confirm_msg`, `context::incarnation`,
`context::reset_peer`, `config::on_peer_restarted`, `event_type::peer_restarted`,
`message_status::peer_restarted`, counters `peers_restarted`,
`messages_peer_restarted`, `stale_incarnation`
([docs/protocol.md](../../docs/protocol.md), "Incarnations"). Wire changes are
listed in [../m0-poc/p1-refactor/wire-changes.md](../m0-poc/p1-refactor/wire-changes.md).

**Consequence kept visible.** A data datagram of the old run still on its way
when the new run is recognised carries no incarnation and is taken as the new
run's (one datagram, delivered once). A restarted peer whose clock stepped back
has an incarnation below the old run's: it is not recognised, its confirmations
are dropped and warned about, and the old state goes only by eviction (today's
behaviour); the false confirmation stays closed because entries must answer the
receiver's run. A message to a peer that never answers stays `queued` until it
ends as `timeout` (not sent).
