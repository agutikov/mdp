# Memory

The library takes all the memory it uses for the network when a context is made, and writes every page of it, so that
the kernel hands out none later. A new peer, a burst, loss and a large message allocate nothing. There is no mode in
which it allocates on demand. What does not fit is refused with a status that is defined and tested, never grown for.

Two keys say how much: `memory_limit` (bytes, default 1 GiB) and `max_peers` (default 64). Every other key that sizes a
queue (`max_enqueued_messages`, `max_enqueued_packets`, `max_rx_queue`, `max_pending_events`, `max_tracked_messages`,
`max_incomplete_messages`, ...) states the most that thing can be; the limit divides what is left among them. A limit
that cannot hold the keys at their smallest form is an error when the context is made (`std::invalid_argument`),
naming both sizes.

## What is taken at the start

One region is mapped with `MAP_POPULATE` (every page written, the pages the default transparent-huge-page setting gives
are huge ones) and cut into parts, by a plan that is a function of the configuration alone (`plan_memory()` in
`src/mdp/memory_plan.h`, the numbers below are pinned by `tests/test_memory_plan.cc`):

| Part | Size | Used for |
| --- | --- | --- |
| peers' parts | `max_peers` equal parts | one peer: the two windows' rings, the queues to and from the engine, the tracked states, the lists of its slots, its nodes |
| message slots | all that is left, in slots of `block_size + 64` bytes | messages of one datagram, to send (a slot each, shared by the peers) |
| delivery | a ring of `max_rx_queue` entries and blocks for as many messages | received messages waiting for `receive()` or `take()` |
| events | a ring of `max_pending_events` entries | `poll_events()` |
| nodes | records of the peers and of the peer table | |
| send blocks | a sixteenth of the limit, in blocks of `block_size` (a multiple of 4096 starts every block on a page) | the blocks of a larger message to send: `send()` copies into them, `claim_message()` lends them; each peer is guaranteed half of them in equal parts, the other half is shared |
| reassembly blocks | a sixteenth of the limit (or `max_reassembly_bytes` when that is less), in blocks | the blocks of a larger message being received, and of one received and not yet released; a message takes all its blocks at its first block |
| lists of free blocks | 8 bytes a block of the two pools | |
| records | a ninth of the two shares, less what the above take | the lists of blocks a message is, the bitmaps of the messages being reassembled |
| engine | datagram slots and the vectors of a round, from `receive_slots`, `send_slots`, `block_size` | made with `new` at the start and written there |

The kernel's socket buffers are not counted (`socket_receive_buffer`, `socket_send_buffer` ask for them; the kernel
caps them), and neither are the buffers `receive()` hands to the application (they are the application's).

### The derivation

1. The parts that do not depend on the division: engine, delivery, events, nodes. A sixteenth of the limit each is the
   share of reassembly and of send blocks; `max_message_size` and `max_reassembly_bytes` are lowered to them when the
   limit is small (the largest message the keys allow is 7.8 MiB at 1 KiB blocks). `max_send_message_size` is the most
   `send()` and `claim_message()` admit: `max_message_size`, and what one peer can ever hold of the send blocks (its guarantee
   and all that is shared), which is less when `max_peers` is large and the limit small.
2. Of what is left (less a 2 MiB granule for the rounding of the region), the peers' parts take at most half. The
   *span* of a window (the ids of one peer held above its watermark) is the largest power of two from 256 to
   `max_enqueued_packets` for which `max_peers` parts fit that half. A peer's part is the sum of what that span makes
   of its rings, vectors and nodes (`peer_layout`, `memory_plan.cc`): about 716 bytes an id.
3. The message slots are what remains. Each peer is always able to have 256 of them (or `max_enqueued_messages` if
   fewer); the rest are shared first come, first served.

### Examples (1 KiB blocks, defaults otherwise; `tests/test_memory_plan.cc print`)

| | 1 GiB, 64 peers | 1 GiB, 8 peers | 24 GiB, 64 peers | 24 GiB, 1024 peers |
| --- | --- | --- | --- | --- |
| span of a window (ids) | 8192 | 131 072 | 131 072 | 16 384 |
| a peer's part | 5.6 MiB | 43.1 MiB | 43.1 MiB | 8.1 MiB |
| all peers' parts | 358 MiB | 345 MiB | 2758 MiB | 8288 MiB |
| message slots | 495 701 (518 MiB) | 508 617 (531 MiB) | 19 148 107 (20 014 MiB) | 13 853 284 (14 479 MiB) |
| of them guaranteed a peer / shared | 256 / 479 317 | 256 / 506 569 | 256 / 19 131 723 | 256 / 13 591 140 |
| larger messages (all four parts below) | 107 MiB | 107 MiB | 1763 MiB | 1763 MiB |
| send blocks (guaranteed a peer) | 65 536 (512) | 65 536 (4096) | 1 572 864 (12 288) | 1 572 864 (768) |
| reassembly blocks | 32 000 | 32 000 | 32 000 | 32 000 |
| lists of free blocks | 762 KiB | 762 KiB | 12.2 MiB | 12.2 MiB |
| records | 11.2 MiB | 11.2 MiB | 184 MiB | 184 MiB |
| delivery queue (ring and blocks) | 17.2 MiB | 17.2 MiB | 17.2 MiB | 17.2 MiB |
| events ring | 3 MiB | 3 MiB | 3 MiB | 3 MiB |
| engine (`new`) | 18.2 MiB | 18.2 MiB | 18.2 MiB | 18.2 MiB |
| region mapped and written | 1004 MiB | 1004 MiB | 24 556 MiB | 24 556 MiB |

The context takes `region + engine` and never more than `memory_limit`.

## What is refused, and how

| When | Answer | Counted in |
| --- | --- | --- |
| `send()` or `claim()`, a peer holds `max_enqueued_messages` | `send_status::queue_full` | |
| `send()` of one datagram, the pool has no slot for the peer (all shared slots taken, and the peer already has its guaranteed ones) | `queue_full` | `memory.slots_refused`, `messages_refused_memory` |
| `send()` or `claim_message()` of a larger message, the send pool cannot give all its blocks (the peer has its guarantee in use, the shared ones are taken) or the records have no room | `queue_full` (the pool and the queue are as they were: nothing is kept from a draw that fell short) | `memory.blocks_send_refused` or `memory.records_refused`, `messages_refused_memory` |
| `send()` or `claim_message()` of a message above `max_send_message_size` | `message_too_large` | |
| a datagram from an address that has no peer, `max_peers` peers exist | dropped unconfirmed, no record is made | `peers_refused_limit` |
| `connect()`, `max_peers` peers exist | throws `peer_limit_error` | `peers_refused_limit` |
| a data datagram with an id above the receiver's window | dropped unconfirmed; the sender repeats it when its watermark has come on | `window_span_dropped` |
| the first block of a larger message, the reassembly pool has not all its blocks (the received messages not yet released hold theirs) or the records have no room | dropped unconfirmed; the sender repeats it | `blocks_dropped_limit`, `memory.blocks_reassembly_refused` |
| received messages above `max_rx_queue` | dropped unconfirmed | `rx_queue_full` |

A sender (configured as the receiver is) announces its watermark every `watermark_announce_ids` ids, or every quarter of the
span when that is fewer, and keeps the ids it sends within the span less two such periods,
which is how far the receiver's watermark may be behind its own: while a datagram is lost, its sender waits for the
retransmission instead of sending ids the window cannot hold and having them dropped (`tests/test_overflow.cc`). A
sender with another configuration, or a raw sender, can still exceed the window; that is the row above.

A peer's part goes back when its record is gone (eviction after `peer_heartbeat_timeout`, once nothing refers to it);
the next new address gets it.

Worked refusals at 1 GiB with 64 peers (`tests/test_memory_plan.cc`, `tests/test_data_path.cc`):

- Slots: the pool has 495 701, of which 64 x 256 are the peers' guarantees and 479 317 are shared. Peers 1 to 60 each
  queue `max_enqueued_messages` (8192) messages of one datagram: 491 520 slots, 476 160 of them from the shared part. Peer
  61 gets its 256 and the 3157 the shared part has left: 3413 slots, its 3414th `send()` is `queue_full` and
  `memory.slots_refused` counts it. Peer 62, which had nothing, still gets its 256. What is left in the pool, 512 slots, is
  the guarantee of the other 2 peers.
- Peers: a 65th address sends a datagram: dropped, `peers_refused_limit` is 1, no record is made, nothing is allocated;
  `connect()` to it throws `peer_limit_error`; after a peer is evicted the next address is a peer.
- Larger messages: the send pool is 65 536 blocks of 1024 bytes; each of the 64 peers is guaranteed 512 of them and 32 768
  are shared, so one peer can hold 33 280 (`max_send_message_size` is 8 192 000, which is 8000 blocks). Messages of
  the largest size take 8000 blocks each: the 4th is accepted (32 000 blocks in use), the 5th is `queue_full`,
  `memory.blocks_send_refused` is 1, and a 6th changes nothing: `blocks_send_in_use` stays 32 000 and the refusals are 2.

## What is allocated after the start

Nothing, by the library's threads, in the cases `tests/test_data_path.cc` counts with a replacement of `operator new`: a
steady exchange, a new peer in the middle of a burst, loss and its retransmissions, messages of many blocks, and a
budget used up. The exceptions, each the application's own call or an error path:

- `receive()` returns the message in a buffer the application owns (it is allocated by the call, so that the buffer
  outlives the context); `take()` returns views and allocates nothing, `claim_message()`, `commit_message()` and
  `linearize()` allocate nothing either (`tests/test_data_path.cc` counts them, with messages of many blocks, loss, and a
  pool used up).
- `stats_snapshot()`, `peers()`, `message_states()`, `message_trace()`: the vectors they return.
- `open_sender()` and `open_receiver()`: the object, once.
- logging (`spdlog`) and the `filter` hook's delayed, duplicated and corrupted copies.
- the exception `connect()` throws, `stop()` and the destruction of the context.

## Blocks and copies

A message of more than one datagram is a list of blocks of one of the two pools. `send()` copies the message into the
send blocks; `claim_message()` lends them to be written in place, and the engine sends each datagram from the block
itself, at the first transmission and at every retransmission, so that the library copies nothing. A received message
is placed block by block into the reassembly pool (the one copy of the library that stays on the receiving side) and is
read in place by `take()`, or copied out by `receive()` and `linearize()`. `stats.copies` says how many bytes each
copied; `tools/check_payload_copies.py` holds that no other copy of payload bytes is made in the sources.

A block goes back to its pool when nothing refers to its message any more: at the end of a message to send (before
`completed()` reports it, though the round that is handing its datagrams to the kernel keeps it until the round is
over), at `release()` or `receive()` of a message received. The application holds no pointer into a block of a message
it has committed. A message takes all its blocks of a pool or none, so a partly served message never waits for blocks.

## Statistics

`stats.memory` (see [statistics.md](statistics.md)): the limit, the region and the time it took to write it, what is in
use of each part now and at the most, and the refusals of each.

## Cost

A context writes its region when it is made, and the memory stays resident from then on: the resident size of a
process with a context of the default limit is above 1 GiB, whatever it sends. The time it takes is
`stats.memory.start_ns`, read from the context; on the development host `mmap` with `MAP_POPULATE` of 1 GiB took 58 to
83 ms, 4 GiB 300 ms, 8 GiB 780 ms (`tests/test_memory_plan.cc` prints the figure of the default limit). A limit that
the host cannot back with free memory fails in the constructor (`std::system_error` from `mmap`) or, when the host
overcommits, later; locking the memory (`mlock`) is the application's.
