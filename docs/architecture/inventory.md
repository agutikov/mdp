# Inventory of the structures of `src/mdp/`

*Generated* by `tools/gen_diagrams.py` from `tools/architecture_inventory.txt`: do not edit. Every thread,
loop, socket, queue, ring, slot array, map, set, mutex and condition variable that the sources of the
library declare is listed here with the picture that shows it; `tools/gen_diagrams.py --check` fails when
the source declares one that is not listed, and when a listed name or a picture's label no longer exists.

## Threads

| Name | Declared in | What it is | Picture |
| --- | --- | --- | --- |
| `engine_thread` | `src/mdp/instance.h` | mdp-engine: receives, handles, sends, and waits; started and joined by start() and stop() | [threads.dot](threads.svg) |

## Loops

| Name | Declared in | What it is | Picture |
| --- | --- | --- | --- |
| `engine_loop` | `src/mdp/engine.cc` | engine_turn until stop | [threads.dot](threads.svg) |
| `engine_idle` | `src/mdp/engine.cc` | nothing arrived and nothing was sent: spin, or sleep until something does (config::engine_idle) | [threads.dot](threads.svg) |
| `receive_step` | `src/mdp/receiver.cc` | release held datagrams, one recvmmsg that does not wait, and the handling of what it returned | [threads.dot](threads.svg) |
| `handle_rcvd_msgs` | `src/mdp/receiver.cc` | per datagram of a recvmmsg result: filter, handle_datagram; rounds of sends between, in a long result | [threads.dot](threads.svg) |
| `release_held` | `src/mdp/receiver.cc` | releases the datagrams a packet filter delayed and that are due | [threads.dot](threads.svg) |
| `send_round` | `src/mdp/sender.cc` | one round: evict, service messages, data messages, send | [threads.dot](threads.svg) |
| `sender_evict_idle_peers` | `src/mdp/sender.cc` | scans the peers for idle ones at most every next_eviction_check | [threads.dot](threads.svg) |
| `sender_prepare_service_messages` | `src/mdp/sender.cc` | per peer: expiry, confirmations, heartbeat, closing notice | [threads.dot](threads.svg) |
| `sender_prepare_data_messages` | `src/mdp/sender.cc` | per peer: retransmissions due and queued messages | [threads.dot](threads.svg) |
| `sender_send_messages` | `src/mdp/sender.cc` | seal, build the batch, sendmmsg until every datagram of the batch is sent | [threads.dot](threads.svg) |

## Sockets and their holder

| Name | Declared in | What it is | Picture |
| --- | --- | --- | --- |
| `sock` | `src/mdp/instance.h` | the UDP socket of the context, bound to config::listen; the engine's | [threads.dot](threads.svg) |
| `io` | `src/mdp/instance.h` | asio io_context that only holds the socket handle; nothing runs it | [instance.dot](instance.svg) |

## Queues

| Name | Declared in | What it is | Picture |
| --- | --- | --- | --- |
| `delivery` | `src/mdp/instance.h` | messages waiting for receive() or take(), and views not released; pushed by the engine, read and popped by the consumers under rx.mutex | [instance.dot](instance.svg) |
| `events` | `src/mdp/instance.h` | events waiting for poll_events(); pushed by whoever holds the engine lock, popped by poll_events() under ev.mutex | [instance.dot](instance.svg) |
| `send_queue` | `src/mdp/peer.h` | messages from send() to the engine for one peer; pushed under the producer lock, popped by the engine | [state.dot](state.svg) |
| `completions` | `src/mdp/peer.h` | how committed messages ended, as id ranges; pushed by whoever holds the engine lock, popped by the batch_sender of the peer | [state.dot](state.svg) |
| `out_queue` | `src/mdp/peer.h` | messages queued for one peer and not yet transmitted; the engine's | [state.dot](state.svg) |
| `free_` | `src/mdp/payload_memory.h` | message slots of one peer that are free; pushed by the engine, popped by send() and claim() under the producer lock | [state.dot](state.svg) |
| `backlog` | `src/mdp/peer.h` | retransmissions that wait for a datagram of a round, due ones and early ones; the engine's | [state.dot](state.svg) |
| `emit_queue_` | `src/mdp/sender_window.h` | ids of messages with blocks never sent, in order; the engine's | [state.dot](state.svg) |
| `released` | `src/mdp/sender.h` | held datagrams released this round; the engine's | [instance.dot](instance.svg) |

## Slot arrays and datagram buffers

| Name | Declared in | What it is | Picture |
| --- | --- | --- | --- |
| `storage` | `src/mdp/receiver.h` | receive slots: one buffer of rstate.slots slots; the engine's | [instance.dot](instance.svg) |
| `messages` | `src/mdp/receiver.h` | mmsghdr per receive slot, the recvmmsg argument | [instance.dot](instance.svg) |
| `iovecs` | `src/mdp/receiver.h` | iovec per receive slot | [instance.dot](instance.svg) |
| `addrs` | `src/mdp/receiver.h` | source address per receive slot | [instance.dot](instance.svg) |
| `header_store` | `src/mdp/sender.h` | serialized header of each send slot; the engine's | [instance.dot](instance.svg) |
| `payload_store` | `src/mdp/sender.h` | payload area of each send slot; the engine's | [instance.dot](instance.svg) |
| `messages` | `src/mdp/sender.h` | mmsghdr per send slot | [instance.dot](instance.svg) |
| `iovecs` | `src/mdp/sender.h` | header and payload iovec per send slot | [instance.dot](instance.svg) |
| `tags` | `src/mdp/sender.h` | class and peer of each prepared datagram, for the counters | [instance.dot](instance.svg) |
| `scratch` | `src/mdp/sender.h` | one whole datagram, what a packet filter reads | [instance.dot](instance.svg) |
| `batch` | `src/mdp/sender.h` | the mmsghdr list of this round, handed to sendmmsg | [instance.dot](instance.svg) |
| `batch_tags` | `src/mdp/sender.h` | tags of the datagrams of batch | [instance.dot](instance.svg) |
| `gso_messages` | `src/mdp/sender.h` | the batch as messages for UDP_SEGMENT: runs of equal datagrams to one peer | [instance.dot](instance.svg) |
| `gso_iovecs` | `src/mdp/sender.h` | the iovecs of gso_messages | [instance.dot](instance.svg) |

## Rings

| Name | Declared in | What it is | Picture |
| --- | --- | --- | --- |
| `ring_` | `src/mdp/timing.h` | the message trace: fixed-size ring of message records, any thread, under trace_ring::mutex_ | [instance.dot](instance.svg) |
| `ring_` | `src/mdp/pending_store.h` | messages sent and not yet confirmed (ring form), a slot per id, made at the start for the span of the window; the engine's | [state.dot](state.svg) |
| `ring_` | `src/mdp/receiver_window.h` | records of the ids accepted and confirmed that the watermark has not passed (the duplicate set), a slot per id, made at the start for the span of the window; the engine's | [state.dot](state.svg) |

## Maps and sets

| Name | Declared in | What it is | Picture |
| --- | --- | --- | --- |
| `peer_by_addr_` | `src/mdp/peer.h` | peers by remote endpoint; under peer_mutex_ | [state.dot](state.svg) |
| `peer_by_id_` | `src/mdp/peer.h` | peers by id; under peer_mutex_ | [state.dot](state.svg) |
| `held` | `src/mdp/receiver.h` | received datagrams a packet filter delayed, by release time; the engine's | [instance.dot](instance.svg) |
| `held` | `src/mdp/sender.h` | datagrams to send that a packet filter delayed, by release time; the engine's | [instance.dot](instance.svg) |
| `pending_` | `src/mdp/pending_store.h` | messages sent and not yet confirmed (sender window, map form); the engine's | [state.dot](state.svg) |
| `by_deadline_` | `src/mdp/pending_store.h` | retransmission deadlines of single-datagram messages (map form) | [state.dot](state.svg) |
| `far_` | `src/mdp/pending_store.h` | records of the messages beyond the span of that ring | [state.dot](state.svg) |
| `block_deadlines_` | `src/mdp/sender_window.h` | retransmission deadlines of blocks | [state.dot](state.svg) |
| `far_` | `src/mdp/receiver_window.h` | records of the confirmed ids beyond the span of the ring | [state.dot](state.svg) |
| `refused_` | `src/mdp/receiver_window.h` | ids refused while closing, named in the closing notice | [state.dot](state.svg) |
| `refused_by_due_` | `src/mdp/receiver_window.h` | next naming of refused_ | [state.dot](state.svg) |
| `rasm_` | `src/mdp/receiver_window.h` | messages being reassembled: table of blocks, bitmap of blocks | [state.dot](state.svg) |
| `expiry_` | `src/mdp/receiver_window.h` | when an incomplete message is released for lack of progress | [state.dot](state.svg) |
| `report_due_` | `src/mdp/receiver_window.h` | when the next progress report of an incomplete message is due | [state.dot](state.svg) |

## Mutexes

| Name | Declared in | What it is | Picture |
| --- | --- | --- | --- |
| `mutex_` | `src/mdp/engine.h` | the protocol state of the instance | [locks.dot](locks.svg) |
| `mtx` | `src/mdp/peer.h` | per peer: the producer side of its send queue, and the seal | [locks.dot](locks.svg) |
| `peer_mutex_` | `src/mdp/peer.h` | the two peer maps | [locks.dot](locks.svg) |
| `m_` | `src/mdp/memory.h` | the free lists of the node classes, the free parts for peers, the free blocks of the heap of larger messages (each pool its own, leaves) | [locks.dot](locks.svg) |
| `m_` | `src/mdp/payload_memory.h` | the free message slots of all peers and the count each holds | [locks.dot](locks.svg) |
| `mutex` | `src/mdp/wake.h` | the consumers' side of delivery (rx) and of events (ev), and the wait of completed() (mdp_peer::done) | [locks.dot](locks.svg) |
| `lifecycle_mutex` | `src/mdp/instance.h` | start() and stop() | [locks.dot](locks.svg) |
| `error_mutex` | `src/mdp/instance.h` | the first error | [locks.dot](locks.svg) |
| `m_` | `src/mdp/receiver_window.h` | the reassembly budget shared by all peers | [locks.dot](locks.svg) |
| `mutex_` | `src/mdp/timing.h` | the message trace ring | [locks.dot](locks.svg) |
| `m` | `src/mdp/filter.cc` | the random generator and script of one direction of the loss filter | [locks.dot](locks.svg) |

## Condition variables

| Name | Declared in | What it is | Picture |
| --- | --- | --- | --- |
| `cv_` | `src/mdp/wake.h` | receive(), take(), poll_events() and completed() sleep; with sleepers::mutex | [locks.dot](locks.svg) |
| `rx_drained_cv` | `src/mdp/instance.h` | stop() waits for the application to empty delivery; with rx.mutex | [locks.dot](locks.svg) |

## Histograms

| Name | Declared in | What it is | Picture |
| --- | --- | --- | --- |
| `h_` | `src/mdp/timing.h` | latency and recovery histograms: relaxed atomics, no lock | [instance.dot](instance.svg) |
