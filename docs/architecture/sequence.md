# A message and its confirmation

![message from A to B](sequence.svg)

## What to read

- Columns: application and `mdp-send`/`mdp-recv` threads of each side, and the peer lock (with the windows and,
  on B, the `rx_queue`) that they meet at. Arrows are calls or hand-overs, not packets, except through `UDP`.
- One confirmation: B's entry means the message is in B's memory, queued for B's application; A ends the message when it
  reads it (event and state `delivered`), and `receive()` on B says nothing to A (while B's queue is above the share
  `confirmation_hold_percent` the entry is not sent until `receive()` has caught up). B's `mdp-send` prepares the entry when it
  is due and repeats it with back-off until A's watermark passes the id.
- A never waits for B: `send()` returns after the enqueue; the states `queued`, `sent`, `delivered` are the `tracked`
  deque of the peer, advanced by `mdp-send` and `mdp-recv`, and each outcome also appears as an event for
  `poll_events()`.
- The last block shows what makes it reliable: a lost datagram in either direction leaves the id in `pending_`
  until its deadline, and B's duplicate test re-arms the confirmation.

## Where in the code

- `src/mdp/messaging.cc`: `queue_one`, `receive`, `poll_events`
- `src/mdp/peer.cc`: `enqueue`, `collect_tx`, `on_entries`
- `src/mdp/sender_window.cc`: `on_sent`, `settle`, `on_entries`, `poll`, `watermark`
- `src/mdp/sender.cc`: `sstate_prepare_data_msg`, `sstate_prepare_confirmations`, `sender_prepare_service_messages`
- `src/mdp/receiver.cc`: `handle_data_msg`, `handle_confirm_msg`
- `src/mdp/receiver_window.cc`: `classify`, `accept`, `rearm`, `poll`, `on_watermark`
- `src/mdp/context.cc`: `deliver`, `publish_events`, `push_event`
