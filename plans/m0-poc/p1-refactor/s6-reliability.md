# P1-S6 — Reliable delivery: retransmission, duplicates, delivery queue, watermark

**Goal.** Messages that fit one packet are delivered to the application exactly
once, in the presence of loss, duplication and reordering, with bounded state
that is released after completion. This is the stage that makes measurements
mean something ([Q-003](../../decisions/Q-003-goodput-needs-verified-delivery.md)).

Design first (`CLAUDE.md`, *Design before building*): the first commit of this stage is
`../open_questions/reliability-design.md` with **worked packet sequences and
computed states** for: one lost data packet, one lost confirmation, duplicate
data, reordered confirmations, timeout-after-delivery, delivered-confirmation
loss. Work proceeds on the defaults below; the owner may revise them on reading the
note, and a revision reopens only the affected part.

## 6.0 Wire and parsing hardening (wrong answers first)

- F-005: validate every datagram — length ≥ header, `msg_size_bytes` ≤ bytes
  received − header, confirmation entry count from the datagram length, flags
  combination legal; malformed → counted by reason (S4), dropped, never read
  past the datagram. Witness from S1 moves to the regression file.
- F-009: network byte order for all header and confirmation fields; `crc32`
  computed over header-without-crc + payload and checked (config
  `checksum = crc32|off`, default `crc32`; `off` declines to compute, never
  changes an answer). A corrupt packet is dropped and counted.
- Single place for (de)serialization (`wire.h/.cc`), unit tests with fixed byte
  vectors.

## 6.1 State machines as pure classes

`sender_window` (per peer) and `receiver_window` (per peer): no sockets, no
threads, time passed in as an argument, actions returned (packets to emit,
events to publish). Threads call them. Needed to test deterministically
(seeded random, injected clock); not an optimization.

## 6.2 Sender

- Per-peer message id sequence (replaces the global counter; TODO in code).
- Keep each sent message until released: `transmissions` becomes live.
- Retransmit on `packet_retransmission_timeout` with exponential back-off up to
  `max_retries`; then the message is abandoned: event `timeout`, **outcome
  unknown** (the peer may have received it; documented), transmission erased.
- Receive-confirmation → stop retransmitting, event `received_by_peer`.
  Delivered-confirmation → event `delivered_by_peer`; separate delivery timeout.
- **Watermark (F-001):** `complete_confirmed_msg_id` = (smallest id still awaiting
  a received-confirmation) − 1, or last sent id when none pending; abandoned
  messages are removed from "pending" so the watermark can pass them. Monotone
  non-decreasing (asserted; a decrease is detected, warned, nothing claimed).
- Limits: `max_enqueued_messages`, `max_enqueued_packets`; `send()` returns
  "full" rather than growing.

## 6.3 Receiver

- Duplicate suppression: id ≤ peer's watermark → stale, drop; id in the pending
  confirmation set → duplicate, drop payload, **re-arm its confirmation now**
  (the sender retransmitted, so the confirmation probably was lost); else new.
  The pending-confirmation set doubles as the dedup set, so its size is
  bounded by the sender's window (asserted by test, not argued).
- Delivery queue per instance, bounded (`max_rx_queue`); when full the packet is
  dropped **unconfirmed**, so the sender retransmits (back-pressure by loss;
  counted `rx_queue_full`).
- Received-confirmation as today; **delivered-confirmation** emitted when the
  application takes the message from `receive()` (O-003 default: second entry
  type on a free flag bit). Its retransmission and trimming need a second
  watermark or bounded retries — fixed in the design note; this is stage-owner
  question 1.
- Idle-peer eviction (O-004): after `peer_heartbeat_timeout` of silence, if no
  pending transmissions, confirmations, queued or incomplete messages and not
  pinned. Re-creation by a stray packet remains (documented limitation).

## Stage-owner questions (answered in the design note, defaults stand)

1. Delivered-confirmation reliability scheme (second watermark vs bounded retries).
2. Behaviour on a message abandoned by the sender but later arriving
   (default: dropped as stale; counted).
3. Id wrap (54 bits): out of scope; detected at 2^53 with a loud error.

## Tests

- Unit: sender and receiver windows with scripted events; wire vectors.
- **Property tests** (seeded, many sequences; failing seed printed): over random
  interleavings of send, loss, duplication, reordering, delay, clock steps:
  1. each message delivered ≤ 1 time; with retries unlimited and a fair-loss
     network, exactly once;
  2. watermark ≤ (smallest unconfirmed id) − 1 always; never decreases;
  3. `|transmissions| ≤ max_enqueued_messages`, `|pending confirmations| ≤`
     sender window + reordering bound;
  4. after quiescence all per-peer state is empty (eventual cleanup);
  5. **invariance**: shuffling the arrival order of any fixed set of
     packets, duplicating every packet, or changing the number of wall-clock
     threads of the harness yields the same set of delivered messages.
- Integration (two contexts, loopback, filter hook): loss 0/1/10/30/50 %,
  duplication 10 %, reordering, 100k messages, payload pattern verified,
  drain to zero gauges after the generator stops.
- Oracle: a brute-force reference (`tests/oracle/`: ideal reliable channel
  tracking sent/received sets) against which the implementation's
  delivered set is compared in every integration and property test.

## Exit criteria

All of the above in `./run_tests.sh`; F-001, F-002, F-003, F-005, F-007, F-009
dispositions updated; regression file holds every witness; report lists the
wire changes made.

## Sweeps after the last edit

Property tests with a fresh seed batch ×N and a pinned seed set; integration
loss matrix; ASan/UBSan/TSan; S2 invariance scenario with retransmission
disabled by config (must still equal the original on a no-loss run).
