# Inventory of the structures of `src/mdp/`

*Generated* by `tools/gen_diagrams.py` from `tools/architecture_inventory.txt`: do not edit. Every thread,
loop, socket, queue, ring, slot array, map, set, mutex and condition variable that the sources of the
library declare is listed here with the picture that shows it; `tools/gen_diagrams.py --check` fails when
the source declares one that is not listed, and when a listed name or a picture's label no longer exists.

## Threads

| Name | Declared in | What it is | Picture |
| --- | --- | --- | --- |
| `receiver_thread` | `src/mdp/instance.h` | mdp-recv: blocks in recvmmsg, handles each datagram; started and joined by start() and stop() | [threads.dot](threads.svg) |
| `sender_thread` | `src/mdp/instance.h` | mdp-send: rounds of prepare and sendmmsg; started and joined by start() and stop() | [threads.dot](threads.svg) |

## Loops

| Name | Declared in | What it is | Picture |
| --- | --- | --- | --- |
| `receiver_thread_loop` | `src/mdp/receiver.cc` | mdp-recv: release held datagrams, then receiver_thread_task, until stop | [threads.dot](threads.svg) |
| `receiver_thread_task` | `src/mdp/receiver.cc` | one blocking recvmmsg and the handling of what it returned | [threads.dot](threads.svg) |
| `handle_rcvd_msgs` | `src/mdp/receiver.cc` | per datagram of a recvmmsg result: filter, handle_datagram | [threads.dot](threads.svg) |
| `release_held` | `src/mdp/receiver.cc` | releases the datagrams a packet filter delayed and that are due | [threads.dot](threads.svg) |
| `sender_thread_loop` | `src/mdp/sender.cc` | mdp-send: sender_thread_task until stop; no wait except the empty-batch sleep | [threads.dot](threads.svg) |
| `sender_thread_task` | `src/mdp/sender.cc` | one round: evict, service messages, data messages, send | [threads.dot](threads.svg) |
| `sender_evict_idle_peers` | `src/mdp/sender.cc` | scans the peers for idle ones at most every next_eviction_check | [threads.dot](threads.svg) |
| `sender_prepare_service_messages` | `src/mdp/sender.cc` | per peer: expiry, confirmations, heartbeat, closing notice | [threads.dot](threads.svg) |
| `sender_prepare_data_messages` | `src/mdp/sender.cc` | per peer: retransmissions due and queued messages | [threads.dot](threads.svg) |
| `sender_send_messages` | `src/mdp/sender.cc` | seal, build the batch, sendmmsg until every datagram of the batch is sent | [threads.dot](threads.svg) |

## Sockets and their holder

| Name | Declared in | What it is | Picture |
| --- | --- | --- | --- |
| `sock` | `src/mdp/instance.h` | the UDP socket of the context, bound to config::listen; recvmmsg on mdp-recv, sendmmsg on mdp-send | [threads.dot](threads.svg) |
| `io` | `src/mdp/instance.h` | asio io_context that only holds the socket handle; nothing runs it | [instance.dot](instance.svg) |

## Queues

| Name | Declared in | What it is | Picture |
| --- | --- | --- | --- |
| `rx_queue` | `src/mdp/instance.h` | messages waiting for receive(); pushed by mdp-recv under rx_mutex, popped by receive() and drop_unread() | [instance.dot](instance.svg) |
| `events` | `src/mdp/instance.h` | events waiting for poll_events(); pushed by any thread under event_mutex, popped by poll_events() | [instance.dot](instance.svg) |
| `out_queue` | `src/mdp/peer.h` | messages queued by send() for one peer; pushed by the application, popped by mdp-send (collect_tx); under the peer lock | [state.dot](state.svg) |
| `tracked` | `src/mdp/peer.h` | status of the latest messages of one peer, by id; under the peer lock | [state.dot](state.svg) |
| `backlog` | `src/mdp/peer.h` | retransmissions that are due and wait for a datagram slot; mdp-send, under the peer lock | [state.dot](state.svg) |
| `emit_queue_` | `src/mdp/sender_window.h` | ids of messages with blocks never sent, in order; under the peer lock | [state.dot](state.svg) |
| `released` | `src/mdp/sender.h` | held datagrams released this round; mdp-send only | [instance.dot](instance.svg) |

## Slot arrays and datagram buffers

| Name | Declared in | What it is | Picture |
| --- | --- | --- | --- |
| `storage` | `src/mdp/receiver.h` | receive slots: one buffer of MAX_MSG slots; mdp-recv only | [instance.dot](instance.svg) |
| `messages` | `src/mdp/receiver.h` | mmsghdr per receive slot, the recvmmsg argument | [instance.dot](instance.svg) |
| `iovecs` | `src/mdp/receiver.h` | iovec per receive slot | [instance.dot](instance.svg) |
| `addrs` | `src/mdp/receiver.h` | source address per receive slot | [instance.dot](instance.svg) |
| `header_store` | `src/mdp/sender.h` | serialized header of each send slot; mdp-send only | [instance.dot](instance.svg) |
| `payload_store` | `src/mdp/sender.h` | payload area of each send slot; mdp-send only | [instance.dot](instance.svg) |
| `messages` | `src/mdp/sender.h` | mmsghdr per send slot | [instance.dot](instance.svg) |
| `iovecs` | `src/mdp/sender.h` | header and payload iovec per send slot | [instance.dot](instance.svg) |
| `tags` | `src/mdp/sender.h` | class and peer of each prepared datagram, for the counters | [instance.dot](instance.svg) |
| `scratch` | `src/mdp/sender.h` | one whole datagram, what a packet filter reads | [instance.dot](instance.svg) |
| `batch` | `src/mdp/sender.h` | the mmsghdr list of this round, handed to sendmmsg | [instance.dot](instance.svg) |
| `batch_tags` | `src/mdp/sender.h` | tags of the datagrams of batch | [instance.dot](instance.svg) |

## Rings

| Name | Declared in | What it is | Picture |
| --- | --- | --- | --- |
| `ring_` | `src/mdp/timing.h` | the message trace: fixed-size ring of message records, any thread, under trace_ring::mutex_ | [instance.dot](instance.svg) |

## Maps and sets

| Name | Declared in | What it is | Picture |
| --- | --- | --- | --- |
| `peer_by_addr_` | `src/mdp/peer.h` | peers by remote endpoint; under peer_mutex_ | [state.dot](state.svg) |
| `peer_by_id_` | `src/mdp/peer.h` | peers by id; under peer_mutex_ | [state.dot](state.svg) |
| `held` | `src/mdp/receiver.h` | received datagrams a packet filter delayed, by release time; mdp-recv only | [instance.dot](instance.svg) |
| `held` | `src/mdp/sender.h` | datagrams to send that a packet filter delayed, by release time; mdp-send only | [instance.dot](instance.svg) |
| `pending_` | `src/mdp/sender_window.h` | messages sent and not yet received-confirmed; under the peer lock | [state.dot](state.svg) |
| `by_deadline_` | `src/mdp/sender_window.h` | retransmission deadlines of single-datagram messages | [state.dot](state.svg) |
| `block_deadlines_` | `src/mdp/sender_window.h` | retransmission deadlines of blocks | [state.dot](state.svg) |
| `awaiting_` | `src/mdp/sender_window.h` | messages received-confirmed and waiting for the delivered confirmation | [state.dot](state.svg) |
| `awaiting_by_deadline_` | `src/mdp/sender_window.h` | delivery timeouts of awaiting_ | [state.dot](state.svg) |
| `confirmed_` | `src/mdp/receiver_window.h` | ids accepted and confirmed that the watermark has not passed; the duplicate set | [state.dot](state.svg) |
| `delivered_` | `src/mdp/receiver_window.h` | delivered entries still being repeated | [state.dot](state.svg) |
| `refused_` | `src/mdp/receiver_window.h` | ids refused while closing, named in the closing notice | [state.dot](state.svg) |
| `refused_by_due_` | `src/mdp/receiver_window.h` | next naming of refused_ | [state.dot](state.svg) |
| `by_due_` | `src/mdp/receiver_window.h` | when each entry of confirmed_ and delivered_ is next sent | [state.dot](state.svg) |
| `rasm_` | `src/mdp/receiver_window.h` | messages being reassembled: buffer, bitmap of blocks | [state.dot](state.svg) |
| `expiry_` | `src/mdp/receiver_window.h` | when an incomplete message is released for lack of progress | [state.dot](state.svg) |
| `report_due_` | `src/mdp/receiver_window.h` | when the next progress report of an incomplete message is due | [state.dot](state.svg) |

## Mutexes

| Name | Declared in | What it is | Picture |
| --- | --- | --- | --- |
| `mtx` | `src/mdp/peer.h` | per peer: its windows, queues and run state | [locks.dot](locks.svg) |
| `peer_mutex_` | `src/mdp/peer.h` | the two peer maps | [locks.dot](locks.svg) |
| `rx_mutex` | `src/mdp/instance.h` | rx_queue | [locks.dot](locks.svg) |
| `event_mutex` | `src/mdp/instance.h` | events | [locks.dot](locks.svg) |
| `lifecycle_mutex` | `src/mdp/instance.h` | start() and stop() | [locks.dot](locks.svg) |
| `error_mutex` | `src/mdp/instance.h` | the first error | [locks.dot](locks.svg) |
| `m_` | `src/mdp/receiver_window.h` | the reassembly budget shared by all peers | [locks.dot](locks.svg) |
| `mutex_` | `src/mdp/timing.h` | the message trace ring | [locks.dot](locks.svg) |
| `m` | `src/mdp/filter.cc` | the random generator and script of one direction of the loss filter | [locks.dot](locks.svg) |

## Condition variables

| Name | Declared in | What it is | Picture |
| --- | --- | --- | --- |
| `rx_cv` | `src/mdp/instance.h` | receive() waits for a message; with rx_mutex | [locks.dot](locks.svg) |
| `rx_drained_cv` | `src/mdp/instance.h` | stop() waits for the application to empty rx_queue; with rx_mutex | [locks.dot](locks.svg) |
| `event_cv` | `src/mdp/instance.h` | poll_events() waits for an event; with event_mutex | [locks.dot](locks.svg) |

## Histograms

| Name | Declared in | What it is | Picture |
| --- | --- | --- | --- |
| `h_` | `src/mdp/timing.h` | latency and recovery histograms: relaxed atomics, no lock | [instance.dot](instance.svg) |

## Numbers the pictures show

| Value | Where in the source | Meaning |
| --- | --- | --- |
| 1024 | `src/mdp/protocol.h` | datagrams one recvmmsg call can take: the receive slot count |
| 1024 | `src/mdp/sender.h` | datagram slots of the sender: the largest sendmmsg batch |
| 32 | `src/mdp/sender.cc` | data datagrams per peer per round |
| 32 | `src/mdp/sender.cc` | confirmation datagrams per peer per round |
| 100 | `src/mdp/sender.cc` | milliseconds between scans for idle peers |
| 1ms | `src/mdp/sender.cc` | sleep of a round with nothing to send |
| 1000 | `src/mdp/context.cc` | receive timeout in microseconds, set only with a packet filter |
| 100'000 | `src/mdp/receiver.cc` | datagrams the receive filter may hold back |
| 6 | `src/mdp/sender_window.h` | the back-off doubles up to this power of two |
