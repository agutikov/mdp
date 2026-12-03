# Stop sequence: design note (P2-S5c, W-17)

First commit of the stage; it fixes the rules and the wire change before code.
The owner's idea ([../../ideas/stop-sequence.md](../../ideas/stop-sequence.md)) and the rulings R-24
([Q-014](../../decisions/Q-014-delivered-is-received.md)) and R-25 (O-038, "agree with defaults") bind; the
choices the owner did not make are defaults in the ledger (O-054..O-056). Cited by nothing in the product.

## What the owner asked, in one line each

1. **Closing**: no new peers, no new ids; what was already seen is finished; the context's own messages run on.
2. **Network closed**: nothing seen is incomplete and nothing owed is pending (and every peer saw our last
   confirmations: R-25 linger), or the network budget ran out: stop reading, close the socket.
3. **Application drains**: wait until `receive()` took everything queued, up to the application budget, then drop
   the rest, counted and logged.
4. **Closing notice** (R-25): one new service type, so that a peer ends the refused messages at once as *refused*
   (known not delivered) and does not retry into a closed socket until its retry limit (outcome unknown).

## Definitions

Per peer P of the closing context A (A is the receiver of P's messages; `rwin` is the receiver window):

* `confirmed` (existing): ids A accepted and confirmed that P's watermark has not passed yet.
* `incomplete` (existing): messages of several blocks A received in part.
* **seen** = `confirmed` plus `incomplete` plus ids at or below P's watermark. Everything else is **new**.
* `refused` (new): ids of new messages that arrived while A is closing, not stored, not confirmed. A keeps the id
  until P's watermark passes it, and names it in the closing notice.

A is **closing** from the start of `stop(timeout)` to the end of the process of that context. Only the refusal
decisions below read it: `closing` never changes what is delivered for a message already seen.

## Why the notice lists the refused ids

P (the sender) cannot tell from "A is closing" alone which of its unconfirmed messages A has: a single-packet message
A saw has its confirmation due, perhaps in flight or lost; one A never saw looks the same to P. Ending the first
kind as *refused* would be wrong ("known not delivered" must be true). So the only positive information is A's:
the notice names the ids A refused. P ends exactly those, at once.

## Wire change (one new service type, one new entry type)

Service type `0x02` (`flags = 0x82`), the closing notice. Header: `id` = the incarnation of P's run that A knows (0:
none, as in a confirmation), `size` = payload bytes, `block` = 0. Payload (network byte order): word 0 = A's
incarnation (56 bits, never 0); then 0..n entry words `0x04 << 56 | id` (type `entry_refused`, id in 1..2^53).
`size` is a multiple of 8, at least 8, at most one block. A notice of a 4 KiB block names up to 511 ids. A notice
of another shape is malformed. Packet class `closing` (new counters, see below); a service datagram of any other
type stays `other`.

No other field changes. A notice from an address that has no peer record is dropped and creates none.

## Rules

### A, the closing side (receiver thread)

* New peer (a datagram from an address with no record, any class): no record, no reply; counted
  `peers_refused_closing`.
* Data datagram, known peer, id **new** (single packet: classify = fresh; block: the message has no partial state and
  is not complete): not stored, not confirmed, `refused[id]` armed (due now), counted `messages_refused_closing`
  (datagrams; a retransmission counts again and re-arms the notice). `refused` is bounded by
  `max_pending_confirmations`; beyond it the datagram is dropped and counted, the id is not recorded (the sender
  retransmits and is refused again).
* Data for an id already seen: as before (blocks of an incomplete message are taken and the message completed and
  confirmed; a duplicate of a confirmed id is answered again; at or below the watermark: stale).
* P's watermark passes an id: it leaves `confirmed` and `refused`.

### A, the sender thread, per peer

* Closing notice: sent at once when closing starts, then at every heartbeat delay (an empty notice is what tells P
  A is closing); a notice also goes out as soon as an id is due in `refused` (first send now, then back-off from
  `peer_heartbeat_delay` as confirmation entries). It carries the due ids of `refused`, as many as fit.
* The heartbeat (watermark and incarnation) is still sent: the notice does not replace it. At the start of
  closing every peer is told A's watermark at once (`hello_due`).
* Everything else as before (confirmations, retransmissions of A's own messages).

### P, the notified side

* A notice is read as a confirmation is: the incarnation word (`observe`) decides restart, older run (ignored),
  foreign run (ignored). A notice that answers P's run, or answers none (0), marks the peer **closing** for the run
  of A it names. Ids are applied only when it answers P's run.
* Each listed id still pending ends **refused** (event and state `refused_by_peer`, counter
  `messages_refused_by_peer`); it is removed from the window, so P's watermark passes it. An id not pending (already
  confirmed, ended) is ignored and counted in `confirmations_ignored`.
* Messages P has queued but not sent to a closing peer end *refused* without being sent (known not delivered);
  `send()` to it is still accepted and the message ends the same way. A message already sent and not named keeps
  its fate: confirmed (a confirmation is on its way) or retransmitted and refused when it reaches A, or, after the
  socket is closed, `timeout`.
* While the peer is closing, P announces its watermark each time it advanced (a heartbeat), so that A sees it at
  once and not at the next heartbeat delay.
* A restart of A (greater incarnation: restart rules of Q-008) clears the mark.

### Step 2, when the network is quiet

For every peer that is not blacklisted: A's own queue and backlog empty, nothing pending, `incomplete = 0`,
nothing owed unsent, `confirmed = 0` (linger: P's watermark passed every id A confirmed), `refused = 0` (P knows
every refusal and its watermark passed). Bounded by the network budget; when it runs out the sequence goes on with
what is left (`stop()` returns false). Then both threads stop, the socket is closed (the kernel drops later
arrivals), and `local_endpoint()` keeps answering (cached).

### Step 3, the application

Wait until the delivery queue is empty (woken by `receive()`), up to the application budget. What remains is dropped,
counted in `messages_dropped_at_stop` (instance and per peer) and logged once with the number; `stop()` returns
false. After the socket is closed no delivered-confirmation is sent (that second confirmation goes in P5).

### The two budgets

`stop(timeout)` is `stop(timeout, timeout)`; `stop(network, application)` is the form with two budgets; the total is
at most their sum. `stop()` and `stop(0)` stay immediate (no sequence). A sequence is run when either budget is
positive; a network budget of 0 closes the socket at once and drains the application only.

## Worked sequences

All use block 4096, `rto` = 200 ms, `d` = `peer_heartbeat_delay` = 100 ms, A = the closing context, B = a peer
sending to A with ids 1.. (B's window, then A's, are listed as `{set}`).

### S1. A new id and a queued message are refused, the rest is confirmed

Before: B sent 1, 2, 3 (A took them: `confirmed = {1,2,3}`, queue of A's application holds 1, 2, 3, confirmations
for 1..3 in flight); id 4 is in flight; B's queue holds id 5 (not yet sent). A: `stop(2 s, 2 s)`.

| t (ms) | event | state afterwards |
| --- | --- | --- |
| 0 | A closing; notice N1 (answers B, ids: none) and heartbeat (watermark 0) go out | A: `confirmed={1,2,3}`, `refused={}` |
| 1 | B reads N1: peer closing; its queued id 5 ends `refused_by_peer`, never sent; `skip(5)` | B: pending `{1,2,3,4}` (confirmations not yet read), last_sent 5 |
| 1 | confirmations for 1, 2, 3 reach B: `received_by_peer` x3 | B: pending `{4}`, watermark 3 |
| 1 | id 4 reaches A: new, closing: refused | A: `refused={4}`, `messages_refused_closing = 1`; notice N2 (ids: 4) |
| 2 | B reads N2: 4 ends `refused_by_peer` | B: pending `{}`, watermark 5; closing mark, watermark advanced: heartbeat (watermark 5) |
| 2 | A reads the heartbeat: `on_watermark(5)` removes 1..3 and 4 | A: `confirmed={}`, `refused={}`: network quiet |
| 2 | A stops the threads, closes the socket; the application takes 1, 2, 3 | `stop` returns true |

Computed answers: B saw `received_by_peer` for {1,2,3}, `refused_by_peer` for {4,5}, no timeout; A's application got
exactly {1,2,3}; counters A: `messages_refused_closing` 1, `messages_dropped_at_stop` 0; B: `messages_refused_by_peer`
2.

### S2. A confirmation lost after the socket would have closed (linger)

B sent id 1; A took it and sent the confirmation (lost on the way); A: `stop(2 s, 2 s)` at t = 10 ms.

| t (ms) | event | state afterwards |
| --- | --- | --- |
| 10 | A closing, notice and heartbeat go out; no new id | A: `confirmed={1}`: not quiet (linger) |
| 200 | B retransmits 1 (first retransmission: `rto`) | |
| 200 | A: duplicate, confirmation re-armed and sent | |
| 200 | B: `received_by_peer(1)`, pending `{}`, watermark 1, heartbeat | |
| 201 | A: `on_watermark(1)`: `confirmed={}`: quiet; socket closed | `stop` returns true after about 190 ms |

Without the linger A closes at t = 10 ms: B retransmits into the closed socket at 200, 600, 1400, ... and gives
the message up at 3000 ms as `timeout` although A's application has it. The test of this case drops the first
confirmation by a scripted filter rule and counts, not times.

### S3. A peer that appears while closing, and a message of several blocks

A closing. C (no record) sends id 1: `rx_data_packets` +1, `peers_refused_closing` 1, `peer_count` unchanged, nothing sent
to C. C's message ends `timeout` at C after its retry limit (C is never answered: outcome unknown, not refused).
B (known) has message 7 of three blocks; A holds blocks 0 and 1 (incomplete); block 2 arrives: the message completes
and is confirmed (`seen` rule). Block 0 of message 8 arrives: new: refused, `refused={8}`, listed in the next
notice; B ends 8 as `refused_by_peer`; B's blocks 1 and 2 of message 8, still in flight, arrive later: id 8 has
no partial state: refused again (idempotent, re-armed).

### S4. The application never calls receive()

A holds three confirmed messages in the delivery queue; `stop(1 s, 300 ms)`. The network part is quiet after the
peer's watermark passes (about 1 round); the socket closes; the application part waits 300 ms; the queue still holds
3: dropped. `messages_dropped_at_stop` = 3 (instance and peer), one warning "3 confirmed message(s) were not taken by
the application", `stop` returns false after about 300 ms plus the network part; the senders saw `received_by_peer`
for all three (the confirmation promise is the application's to keep once it holds the message: R-24, the loss is
counted, never silent).

## Invariance (the exit criterion, how the test holds it)

Two contexts, B sends 4 KiB messages to A in a request/response run; filters on both sides drop, duplicate and
reorder datagrams from a seeded generator; A is stopped when A's receive counter reaches a seed-dependent number
(counter-based, no sleeps), while A's application keeps calling `receive()` on another thread. After `stop`
returns and B has no pending message: the set of ids B saw `received_by_peer` equals the set A's application
received; every other id ended `refused_by_peer` (or timed out only where the filter dropped the notice for the whole
retry limit: the test sizes the limit so that cannot happen); several seeds and stop counters.

## Defaults (ledger)

O-054 two budgets and their API shape, O-055 the notice names the ids and what a closing peer does, O-056 what the
closing side does for an unknown address and after the socket is closed.

## Open point found while building (parked, not acted on; owner question O-059)

Both ends stopping at once: A closes its socket first; a message B sent that reached A after that is neither
confirmed nor named in a notice (A never saw it), so B's `stop` waits for it up to its network budget and returns
false, and B's sender reports `timeout` (outcome unknown) after the retry limit. Correct by the rules above and
bounded, but slow in the common "both sides shut down together" case. A candidate remedy is a final notice at the
socket close that carries the highest id seen, so a peer can end the ids above it as refused; it adds a field to the
notice, so it is the owner's call (wire change). The test `stop_sequence` (both ends stop) asserts the invariant
sets, not the return values.

The options and the default (leave as is) are the owner-ledger question O-059.
