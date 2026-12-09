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
| heap of larger messages | a sixteenth of the limit for reassembly and a sixteenth for send copies, a ninth more for records and gaps | the copy `send()` makes of a larger message, reassembly buffers, and their records: one pool, whichever asks first |
| engine | datagram slots and the vectors of a round, from `receive_slots`, `send_slots`, `block_size` | made with `new` at the start and written there |

The kernel's socket buffers are not counted (`socket_receive_buffer`, `socket_send_buffer` ask for them; the kernel
caps them), and neither are the buffers `receive()` hands to the application (they are the application's).

### The derivation

1. The parts that do not depend on the division: engine, delivery, events, nodes. A sixteenth of the limit each is the
   share of reassembly and of send copies; `max_message_size` and `max_reassembly_bytes` are lowered to them when the
   limit is small (the largest message the keys allow is 7.8 MiB at 1 KiB blocks).
2. Of what is left (less a 2 MiB granule for the rounding of the region), the peers' parts take at most half. The
   *span* of a window (the ids of one peer held above its watermark) is the largest power of two from 256 to
   `max_enqueued_packets` for which `max_peers` parts fit that half. A peer's part is the sum of what that span makes
   of its rings, vectors and nodes (`peer_layout`, `memory_plan.cc`): about 740 bytes an id.
3. The message slots are what remains. Each peer is always able to have 256 of them (or `max_enqueued_messages` if
   fewer); the rest are shared first come, first served.

### Examples (1 KiB blocks, defaults otherwise; `tests/test_memory_plan.cc print`)

| | 1 GiB, 64 peers | 1 GiB, 8 peers | 24 GiB, 64 peers | 24 GiB, 1024 peers |
| --- | --- | --- | --- | --- |
| span of a window (ids) | 8192 | 131 072 | 131 072 | 16 384 |
| a peer's part | 5.8 MiB | 44.2 MiB | 44.2 MiB | 8.3 MiB |
| all peers' parts | 370 MiB | 354 MiB | 2830 MiB | 8544 MiB |
| message slots | 483 861 (506 MiB) | 499 647 (522 MiB) | 19 078 864 (19 940 MiB) | 13 608 003 (14 223 MiB) |
| of them guaranteed a peer / shared | 256 / 467 477 | 256 / 497 599 | 256 / 19 062 480 | 256 / 13 345 859 |
| heap of larger messages | 107 MiB | 107 MiB | 1763 MiB | 1763 MiB |
| delivery queue (ring and blocks) | 17.6 MiB | 17.6 MiB | 17.6 MiB | 17.6 MiB |
| events ring | 3 MiB | 3 MiB | 3 MiB | 3 MiB |
| engine (`new`) | 18.2 MiB | 18.2 MiB | 18.2 MiB | 18.2 MiB |
| region mapped and written | 1004 MiB | 1004 MiB | 24 556 MiB | 24 556 MiB |

The context takes `region + engine` and never more than `memory_limit`.

## What is refused, and how

| When | Answer | Counted in |
| --- | --- | --- |
| `send()` or `claim()`, a peer holds `max_enqueued_messages` | `send_status::queue_full` | |
| `send()` of one datagram, the pool has no slot for the peer (all shared slots taken, and the peer already has its guaranteed ones) | `queue_full` | `memory.slots_refused`, `messages_refused_memory` |
| `send()` of a larger message, the heap has no room for its copy or its record | `queue_full` (the heap and the queue are as they were) | `memory.large_refused`, `messages_refused_memory` |
| `send()` of a message above `max_message_size` in effect | `message_too_large` | |
| a datagram from an address that has no peer, `max_peers` peers exist | dropped unconfirmed, no record is made | `peers_refused_limit` |
| `connect()`, `max_peers` peers exist | throws `peer_limit_error` | `peers_refused_limit` |
| a data datagram with an id above the receiver's window | dropped unconfirmed; the sender repeats it when its watermark has come on | `window_span_dropped` |
| a block of a larger message, the heap has no room for its reassembly | dropped unconfirmed | `blocks_dropped_limit` |
| received messages above `max_rx_queue` | dropped unconfirmed | `rx_queue_full` |

A peer's part goes back when its record is gone (eviction after `peer_heartbeat_timeout`, once nothing refers to it);
the next new address gets it.

Worked refusals at 1 GiB with 64 peers (`tests/test_memory_plan.cc`, `tests/test_data_path.cc`):

- Slots: the pool has 483 861, of which 64 x 256 are the peers' guarantees and 467 477 are shared. Peers 1 to 58 each
  queue `max_enqueued_messages` (8192) messages of one datagram: 475 136 slots, 460 288 of them from the shared part. Peer
  59 gets its 256 and the 7189 the shared part has left: 7445 slots, its 7446th `send()` is `queue_full` and
  `memory.slots_refused` counts it. Peer 60, which had nothing, still gets its 256. What is left in the pool, 1024 slots, is
  the guarantee of the other 4 peers.
- Peers: a 65th address sends a datagram: dropped, `peers_refused_limit` is 1, no record is made, nothing is allocated;
  `connect()` to it throws `peer_limit_error`; after a peer is evicted the next address is a peer.
- Larger messages: the heap is 107 MiB (112 361 472 bytes). Messages of the largest size, 8 192 000 bytes, take 8 192 000
  bytes of heap and about 98 KB of records each: the 13th is accepted (107 774 784 bytes in use), the 14th is
  `queue_full`, `memory.large_refused` is 1, and a 15th changes nothing: `large_in_use` stays 107 774 784.

## What is allocated after the start

Nothing, by the library's threads, in the cases `tests/test_data_path.cc` counts with a replacement of `operator new`: a
steady exchange, a new peer in the middle of a burst, loss and its retransmissions, messages of many blocks, and a
budget used up. The exceptions, each the application's own call or an error path:

- `receive()` returns the message in a buffer the application owns (it is allocated by the call, so that the buffer
  outlives the context); `take()` returns views and allocates nothing.
- `stats_snapshot()`, `peers()`, `message_states()`, `message_trace()`: the vectors they return.
- `open_sender()` and `open_receiver()`: the object, once.
- logging (`spdlog`) and the `filter` hook's delayed, duplicated and corrupted copies.
- the exception `connect()` throws, `stop()` and the destruction of the context.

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
