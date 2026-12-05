# F-071 — A message can be given up after fewer retransmissions than `retransmission_retry_limit`, or none

**Kind:** bug (library, reliability). **Status:** confirmed (`tools/witnesses/F-071`), found by P4a-S5, older than the stage (the
witness prints the same against the commit the stage started on, `1c2cc26`), open: not fixed ([O-142](../../owner-ledger.md)).

**Reproduction** (after `ninja -C build`; the driver's clock is made up, the output is the same in every run):

```
$ tools/witnesses/F-071/run.sh
32 datagrams a round throughout: 256 of 256 messages given up (retry limit 3)
  after 3 retransmissions handed out: 256
32 datagrams a round, 1 from round 8 on: 256 of 256 messages given up (retry limit 3)
  after 0 retransmissions handed out: 111
  after 1 retransmissions handed out: 145
```

**Cause.** `sender_window::poll()` (`src/mdp/sender_window.cc:307`) takes every message whose deadline passed, counts an attempt,
sets the next deadline and returns it for retransmission, whatever the caller can send. `mdp_peer::collect_tx()`
(`src/mdp/peer.cc:244`) puts all of them on the peer's `backlog` and hands out at most as many as the round has room for. A message
that waits there longer than its next wait is counted again, queued a second time, and in the end abandoned: with datagrams it was
never sent. Blocks of larger messages are not affected (`sender_window::take()` counts a block when it hands it out). An abandoned
or confirmed message's copy stays on the backlog and is sent later all the same (the receiver drops it as stale or duplicate).

**Reach.** The room of a round is what is left of the sender's slots (`send_slots`, 1024) and at most `max_data_datagrams_per_peer`
(32) per peer. It takes more retransmissions falling due within one wait than the rounds of that wait have room for: the room shrinks
(other peers or confirmations take the slots) or the rounds get slower while many messages are unconfirmed. With a room that stays
the same, first transmissions are paced by it too and the witness's first run gives every message its three retransmissions. Smaller
values of the two keys make it easier to reach.

**Effect.** The event `timeout` (outcome unknown) comes after the time of the schedule, as documented, but the datagram was sent
fewer times than the key says: on a lossy path a message can be given up that further transmissions would have delivered.

**What a fix has to keep.** The time after which a message to a silent peer is given up whatever the load (`hold_limit`, the
documented sum of the waits), the order of retransmissions before new data, and the work of a round (no scan of the backlog).
