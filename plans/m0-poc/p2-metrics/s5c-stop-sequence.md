# P2-S5c — Stop sequence: stopping loses nothing that was confirmed

**Goal.** With Q-014 a confirmation means the message is in the application's
hands (the library's memory inside the application process). `stop(timeout)`
keeps that promise: every message the library confirmed reaches `receive()`,
unless the application does not take it in time, and then the loss is counted
and logged. The owner's idea, kept in
[../../ideas/stop-sequence.md](../../ideas/stop-sequence.md); work item W-17 of
`../../protocol-goals.md`.

Today `stop(timeout)` refuses new `send()` calls and runs until the accepted
messages are confirmed or timed out and owed confirmations were sent once; the
receiving side meanwhile still takes new peers and new messages, and stopping
does not wait for the application to empty the delivery queue
(`include/mdp/context.h:88-96`).

## Work

The owner's order:

1. **Closing.** `send()` refused (as today). New peers are refused: no record,
   no confirmation. New message ids from known peers are refused: not stored,
   not confirmed. Blocks of messages already seen are still taken and
   confirmed, duplicates of confirmed ones still answered; the context's own
   pending messages run on to their confirmation or timeout.
2. **Network closed.** When nothing seen is incomplete and nothing owed is
   pending (or the network part of the timeout has run out), the context stops
   reading and closes the socket; the kernel drops what arrives after that.
3. **Application drains.** Wait until the application has taken every queued
   message with `receive()`, up to the timeout; then drop the rest, counted and
   logged with the number.

Points settled by the owner (O-038, R-25: "agree with defaults"):

- **Closing notice.** A service packet telling each peer that new ids are
  refused, so its sender ends those messages at once as refused (known not
  delivered: an application can send them elsewhere) instead of retrying into a
  closed socket until its retry limit (outcome unknown). Yes, one new service
  type.
- **Linger for the last confirmations.** A confirmation lost after the socket
  closed makes the sender end a delivered message as timed out. Step 2
  waits until each peer's announced watermark has passed every id confirmed to
  it (the peer has seen the confirmations), bounded by the network timeout.
- **Timeouts.** Two budgets, one for the network part (steps 1-2), one
  for the application part (step 3).

## Files in scope

`src/mdp/context.cc`, `src/mdp/receiver.cc`, `src/mdp/sender.cc`,
`src/mdp/peer.{h,cc}`, `src/mdp/receiver_window.{h,cc}`,
`include/mdp/context.h`, `include/mdp/messages.h`, `include/mdp/stats.h`
(generators), `docs/api.md`, `docs/protocol.md`, `src/peer/` (its drain uses
the sequence), `tests/`.

## Exit criteria

- Invariance: in a 4 KiB request/response run stopped mid-flight, with packets
  dropped, duplicated and reordered by the filter, the set of messages the
  sender saw confirmed equals the set the receiving application got from
  `receive()`, for several seeds and stop moments.
- A peer that appears while closing gets no record; a message with a new id
  while closing is not confirmed (and, with the notice, ends as refused at its
  sender).
- An application that never calls `receive()`: the stop ends at the timeout,
  the dropped count is reported, nothing hangs.
- Gate green.

## Sweeps after the last edit

Gate; heavy suite; the loss matrix.
