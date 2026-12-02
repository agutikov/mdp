# Reliable delivery: design note (P1-S6)

> Superseded in part by [Q-014](../../decisions/Q-014-delivered-is-received.md) (owner, O-036): the delivered
> confirmation and its repeats are removed in P5; the received confirmation is "delivered".

First commit of the stage; it fixes the rules before code. Defaults of the
stage brief stand; the owner may revise them on reading (a revision reopens only
the affected part). Cited by nothing in the product.

## Vocabulary and state

Per peer, two pure state machines (no sockets, threads or clocks; `now` is an
argument, actions are returned):

* `sender_window` (data we send to the peer): `pending` = id -> {attempts,
  deadline}, the messages transmitted and not yet received-confirmed;
  `awaiting_delivery` = id -> deadline, received-confirmed, no delivered
  confirmation yet; `last_sent`; `watermark`.
* `receiver_window` (data the peer sends us): `pccmid` = highest watermark the
  peer announced (ids <= pccmid are settled at the sender); `pending_conf` =
  id -> {attempts, due}, ids we accepted and confirmed (received entry) that the
  peer's watermark has not passed yet; `delivered_out` = id -> {attempts, due},
  delivered entries still being repeated.

Wire (all fields network byte order): 20-byte header `flags_and_id(8)`,
`msg_size(4)`, `block_seq(4)`, `crc32(4)`; confirmation payload = watermark word
followed by entry words; an entry word has its flag byte on top and the id in
the low 56 bits: `0x40` = received (as today), `0x08` = delivered (new).

Times below: `rto` = `packet_retransmission_timeout` = 200 ms,
`max_retries` = 3, `d` = `peer_heartbeat_delay` = 100 ms. Transmission k
(k = 0 first, 1.. retransmissions) is followed by a wait of `rto * 2^min(k,6)`;
after retransmission `max_retries` the next deadline abandons the message.
With these numbers: transmissions at 0, 200, 600, 1400 ms; abandoned at
3000 ms.

Rules, sender: on first transmission of id: `pending[id] = {0, now+rto}`,
`last_sent = id`. Entry received for id: if pending -> erase, event
`received_by_peer`, `awaiting_delivery[id] = now + delivery_timeout`; if
already awaiting or unknown -> ignored and counted. Entry delivered: from
pending (received entry was lost) -> event `received_by_peer` and
`delivered_by_peer`; from awaiting -> `delivered_by_peer`; else ignored.
`watermark = pending.empty ? last_sent : min(pending) - 1`; a computed value
below the last one returned is an anomaly: counted, warned, the earlier value is
kept (nothing claimed).

Rules, receiver, per data packet with id i: `i <= pccmid` -> stale, dropped,
counted, no reply; `i in pending_conf` -> duplicate, payload dropped, counted,
its entry re-armed (due now); else new: if the delivery queue is full -> dropped
unconfirmed (`rx_queue_full`), otherwise queued, `pending_conf[i]` created (due
now). A watermark packet raises `pccmid` (never lowers it: older service packets
may arrive late) and erases `pending_conf` ids <= pccmid. Entries are sent when
due; after a send an entry's next due time is `now + d * 2^min(attempts,6)`
(attempts counted from 1). When `receive()` hands message i to the application:
`delivered_out[i] = {0, now}`.

## Worked sequences

Notation: `S` sender, `R` receiver, `->` delivered, `-x` lost. Network latency
1 ms, everything else instantaneous. `W` is the watermark S announces.

### 1. One lost data packet

S sends ids 1,2,3 at t=0; id 2 is lost.

| t (ms) | event | S pending | S W | R pending_conf | R queue | R pccmid |
| --- | --- | --- | --- | --- | --- | --- |
| 0 | S transmits 1,2,3 | {1,2,3} | 0 | - | - | 0 |
| 1 | R gets 1 and 3 (2 lost); new; entries 1,3 sent | {1,2,3} | 0 | {1,3} | [1,3] | 0 |
| 2 | S gets entries 1,3: events received(1), received(3) | {2} | 1 | {1,3} | [1,3] | 0 |
| 100 | heartbeat W=1 reaches R: trims 1 | {2} | 1 | {3} | [1,3] | 1 |
| 200 | S poll: id 2 due, retransmission 1, next deadline 600 | {2} (attempts 1) | 1 | {3} | [1,3] | 1 |
| 201 | R gets 2: 2 > 1, not pending: new; entry 2 sent | {2} | 1 | {2,3} | [1,3,2] | 1 |
| 202 | S gets entry 2: received(2) | {} | 3 | {2,3} | [1,3,2] | 1 |
| 300 | heartbeat W=3: R trims 2,3 | {} | 3 | {} | [1,3,2] | 3 |

Delivered to the application: 1,3,2 (arrival order; ids are not re-sorted),
each once. The old rule (watermark = highest confirmed id) would announce 3 at
t=2 and `R` would trim the entry of 2's neighbours while 2 was unconfirmed
(F-001); here W stays 1 until 2 is confirmed.

### 2. One lost confirmation

S sends id 1 at t=0, R receives it and sends entry 1 at t=1; that packet is lost.

| t | event | S pending | S W | R pending_conf | counters |
| --- | --- | --- | --- | --- | --- |
| 1 | R: new, queued, entry 1 sent (lost) | {1} | 0 | {1} | |
| 200 | S retransmits 1 (attempt 1) | {1} | 0 | {1} | retransmissions_data=1 |
| 201 | R: 1 in pending_conf and 1 > pccmid=0: duplicate, payload dropped, entry 1 due now, sent | {1} | 0 | {1} | duplicates_dropped=1 |
| 202 | S: received(1) | {} | 1 | {1} | |
| 300 | heartbeat W=1 trims R | {} | 1 | {} | |

R's own repeat of entry 1 (due at 1+2d=201) coincides with the re-arm: one
entry per poll, never two copies in one packet. The application got the message
once.

### 3. Duplicate data

The network delivers id 5 twice, at t=0 and t=0.5, pccmid=4.

* first copy: 5 > 4, not pending: new, queued, entry 5.
* second copy: 5 in pending_conf: duplicate, dropped, `duplicates_dropped=1`,
  entry 5 re-armed (one more entry on the wire).
* S gets the second entry: 5 is no longer pending nor awaiting delivery
  (if delivered already) or already awaiting: ignored, `confirmations_ignored=1`.
* a third copy arriving after W=5 reached R (pccmid=5): stale, dropped,
  `stale_dropped=1`, no reply.

Queue: [5] once. Computed state after W=5: `pending_conf={}`, `pccmid=5`.

### 4. Reordered confirmations

S sends 1,2,3, all arrive; R confirms in three packets A=[1], B=[2], C=[3]
that reach S in the order C, A, B.

| after | S pending | S W returned | events |
| --- | --- | --- | --- |
| send | {1,2,3} | 0 | |
| C | {1,2} | 0 (min 1, minus 1; 3 is not claimed) | received(3) |
| A | {2} | 1 | received(1) |
| B | {} | 3 | received(2) |

W: 0, 1, 3: non-decreasing. The same reordering of two heartbeats at R (W=3
arrives, then the older W=1): `pccmid` stays 3.

### 5. Timeout after delivery (outcome unknown)

R -> S path is dead; S -> R works. Id 1 sent at 0, `max_retries=3`.

| t | event | S pending | R |
| --- | --- | --- | --- |
| 0 | S transmits | {1: a0} | new, queued, delivered to the application; entry lost |
| 200 | retransmission 1 | {1: a1} | duplicate (dropped), entry lost |
| 600 | retransmission 2 | {1: a2} | duplicate, entry lost |
| 1400 | retransmission 3 | {1: a3} | duplicate, entry lost |
| 3000 | deadline, attempts = max_retries: abandoned | {} | |

At 3000 S emits event `timeout(1)`, state `timed_out`, `last_sent=1`, W=1; the
next heartbeat tells R, which trims. The message *was* delivered: `timeout`
means outcome unknown, documented. A confirmation arriving later is ignored
(`confirmations_ignored`), the state stays `timed_out`.

### 5b. Abandoned, then arrived (stage-owner question 2)

Id 2 is delayed in the network for more than 3000 ms; S abandoned it at 3000
(W passed it). When it arrives: if R already saw W >= 2: stale, dropped, counted
(`stale_dropped`), never delivered. If R has not seen W yet (heartbeat in
flight): it is new, delivered and confirmed; S ignores the confirmation. This is
the only way a message can reach the application after `timeout`, and is part
of "outcome unknown".

### 6. Delivered confirmation lost

`delivery_timeout` = 1000 ms, `delivered_repeats` = 3, d = 100 ms.
Id 1 received at t=1, confirmed (entry received, W trims at ~100). The
application takes it at t=50.

| t | event | R delivered_out | S awaiting_delivery |
| --- | --- | --- | --- |
| 2 | S: received(1) | | {1: 1002} |
| 50 | `receive()` returns 1 | {1: a0, due 50} | {1: 1002} |
| 50 | R sends delivered entry (lost) | {1: a1, due 250} | |
| 250 | retransmission 1 reaches S: delivered_by_peer(1) | {1: a2, due 650} | {} |
| 650 | retransmission 2 (S ignores: unknown, `confirmations_ignored`) | {1: a3, due 1450} | {} |
| 1450 | retransmission 3 sent, entry forgotten | {} | |

Variant, all four sends lost: at t=1002 S emits `delivery_timeout(1)`; the
state stays `received_by_peer`. A delivered entry arriving later is ignored.

## Stage-owner questions

1. **Delivered-confirmation reliability: bounded retries.** The receiver
   repeats each delivered entry `delivered_repeats` times (own config key,
   default 5; one value per message sent is the whole cost: nothing acknowledges
   it) with the same back-off, then forgets it. Rejected: a second watermark. The application takes
   messages in arrival order, not id order, and ids the sender abandoned never
   get delivered: "all ids <= D delivered" has holes, so a second watermark
   needs per-id sets anyway plus a new header field and a rule for holes.
   Bounded retries need no field beyond the entry flag the owner defaulted to,
   keep memory bounded by `delivered_repeats * delivered rate`, and the failure mode
   is visible: S reports `delivery_timeout`, never a wrong state. Cost:
   `delivered_by_peer` is best effort (after `delivered_repeats + 1` consecutive losses of
   its entries it is not reported); `received_by_peer`/`timeout` stay exact.
2. **Abandoned, then arrived:** dropped as stale once the watermark reached
   the receiver and counted (`stale_dropped`); before that it is delivered (5b).
3. **Id wrap:** ids are 54 bits; the sender detects `next id > 2^53` and the
   instance stops with error `id_space_exhausted` (loud, logged); the receiver
   drops an id of 0 or above 2^53 as malformed (`malformed_id`). No wrap
   handling in M0.

## Other decisions

* **Limits.** `max_enqueued_messages` bounds queued plus transmitted-unconfirmed
  messages to one peer (`send()` returns `queue_full`); `max_enqueued_packets`
  bounds the *id span* `last_sent - watermark` (the sender holds back queued
  messages while the span is full; this, not the count of unconfirmed messages,
  is what bounds the receiver's `pending_conf`: one stuck message keeps the
  watermark back, so without the span rule newer ids would pile up at the
  receiver without limit; found by the property test). `max_rx_queue` bounds the instance's delivery queue; a
  full queue drops the packet unconfirmed (`rx_queue_full`) so the sender
  retransmits. The receiver's `pending_conf` is bounded by the sender's window
  plus reordering; test-asserted; the 1,000,000 hard limit remains as a guard
  against a misbehaving peer.
* **Zero-size messages (F-011):** not part of the protocol: `send()` rejects them
  (as today); a received data datagram with size 0 is malformed
  (`malformed_empty_message`), dropped unconfirmed. No zero-length memcpy remains.
* **Checksum:** crc32 (IEEE) over the 16 header bytes before the crc field and
  the payload. `checksum=off` writes 0 and skips the check; both ends should use
  the same setting (an `on` receiver drops the packets of an `off` sender).
* **Stop.** `stop(drain_timeout)`: with 0 (default) immediate, as now. With a
  timeout, `send()` refuses new messages and the threads keep running until
  every accepted message is confirmed or timed out, and no confirmation or
  delivered entry has still to be sent for the first time, or the timeout
  expires; returns whether it drained. Delivery queue contents are not waited
  for.
* **Idle eviction (O-004):** a peer not pinned, silent for
  `peer_heartbeat_timeout`, with nothing queued, in flight, awaiting delivery,
  pending confirmation, undelivered or unsent is evicted (`on_peer_evicted`
  called from a library thread). A stray packet creates it again with a new id;
  a peer that restarts and reuses ids is not recognised (limitation, no session
  ids). Pending confirmations are never discarded by eviction: dropping them
  would break exactly-once after a long partition.
* **Filter hook (O-002):** `config::filter` is called per datagram on TX and
  RX and returns drop / duplicate / delay; the library ships a seeded
  implementation (`mdp::loss_filter`). Delays on RX need a receive timeout, set
  only when a filter is configured.
