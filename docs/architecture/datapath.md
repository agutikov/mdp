# The way of a datagram

![receive path and send path](datapath.svg)

## What to read

- Receive, left. The kernel copies a datagram into a slot of `rstate.storage` (copy 1). From there everything
  works on a view of the slot: `wire::parse` checks the header and, when `config::checksum` is `crc32c`, the checksum;
  `peer_for` finds the peer by source address. A single-datagram message is copied into a delivery block
  (copy 2, `delivery_blocks`: messages packed into chunks that are reused once everything in them has been read),
  and `receive()` copies it from there into the buffer it returns (copy 3, on the application's thread).
  A block of a larger message is copied into its block of the reassembly pool (copy 2; the message takes all its blocks
  at its first one); the table of the blocks of a complete message is moved to the queue, `receive()` copies them into
  the buffer it returns (copy 3) and `take()` lends them as they are. Confirmations and closing notices carry no payload to the application: they move the sender
  window and become events.
  With `receive_coalescing` the socket asks for `UDP_GRO`: the kernel may put several datagrams of one sender into one slot,
  one behind the other, and name their length in a control message (`rstate.controls`); `handle_rcvd_msgs` cuts the slot into
  them again and every one goes the same way as one received alone. A slot is then 65535 bytes and there are 64 at most.
- A datagram that cannot be queued (`delivery` at `config::max_rx_queue`, reassembly limits) is dropped
  unconfirmed and counted; the sender retransmits.
- Send, right. A message of one datagram is copied by `send()` into a message slot of the peer (copy 1, `message_slots`;
  once for every peer the call names). It stays there until it has an outcome: the sender window borrows the bytes, the
  engine writes the header in front of them, and `sendmmsg` takes header and payload from the slot into the kernel
  (copy 2), at the first transmission and at every retransmission. A slot whose message ends while a round of sends is
  being built is given back after the round.
  A larger message is a list of blocks of the send pool (`block_list`), which travels as a `shared_ptr` through the peer's
  queues and the sender window: `send()` copies the message into the blocks (copy 1), or the application writes them
  (`claim_message()`) and nothing is copied. The header is encoded into `sstate.header_store`; the payload `iovec` of the
  datagram points at the block, and `sendmmsg` gathers both (copy 2, the kernel's), at the first transmission and at every
  retransmission. The datagram slot holds the list until the round has been handed to the kernel, so a block is not free
  while a datagram points into it. Confirmations are encoded straight into a datagram slot.
  With `send_segmentation` (default true) `sstate_group` turns the batch into messages: a run of datagrams to one peer that are
  equal in size, the last one possibly shorter, at most 64 and at most 65507 bytes, is one message with the control message
  `UDP_SEGMENT` (`sstate.gso_messages`, `sstate.gso_iovecs`), which the kernel cuts into the same datagrams again; the datagrams
  on the wire are the same. The datagrams of a message longer than `send_segmentation_max_message` are never joined: nothing
  but the sender's speed paces so long a burst. A kernel or device that does not take segmentation turns it off for the instance
  (the option is asked for at construction; later `EINVAL`, `EIO`, `EOPNOTSUPP`, `ENOPROTOOPT`); after any other error of a
  joined message the rest of the batch is sent one datagram to a message, where the error is handled as without the key
  (`tests/test_segmentation.cc` holds the rules of the kernel, these cases and the same messages either way).
- Datagram slots of both directions are allocated when the context is created and reused; message slots (the pool, `slot_pool`) and delivery
  blocks (chunks) are cut from the region of `memory_limit` when the context is made. The batch size of a call is the datagram
  slot count (`receiver_state::slots` for receive, `sender_state::datagram_slots` for send: the keys
  `receive_slots` and `send_slots`), and per round
  the engine takes a bounded number of datagrams of confirmations and of data from each peer
  (`max_confirmation_datagrams_per_peer`, `max_data_datagrams_per_peer`, of which `block_share_percent` is kept for blocks while a queued message waits).
- Without a packet filter the dashed boxes are not on the path. With one, a delayed datagram is copied into a
  held buffer and a sent datagram is copied once into `sstate.scratch` for the filter to read.

## Where in the code

- `src/mdp/receiver.cc`: `receive_step`, `handle_rcvd_msgs`, `filter_rx`, `handle_datagram`, `peer_for`, `handle_data_msg`, `handle_block_msg`, `handle_confirm_msg`, `handle_closing_msg`
- `src/mdp/receiver.h`: `receiver_state`, `slots`, `controls`, `held`
- `src/mdp/receiver_window.cc`: `classify`, `add_block`, `poll`
- `src/mdp/context.cc`: `deliver`, `publish_events`, `push_event`
- `src/mdp/messaging.cc`: `queue_one`, `receive`
- `src/mdp/peer.cc`: `collect_tx`, `enqueue`
- `src/mdp/sender_window.cc`: `on_sent`, `on_lent`, `take`, `poll`
- `src/mdp/payload_memory.h`: `message_slots`, `delivery_blocks`
- `src/mdp/sender.cc`: `sstate_prepare_slot_msg`, `sstate_prepare_msg`, `sstate_prepare_block_msg`, `sstate_prepare_confirmations`, `sstate_seal`, `sender_build_batch`, `slot_datagram`, `sender_send_messages`
- `src/mdp/sender.h`: `sender_state`, `payload_store`, `header_store`, `scratch`
