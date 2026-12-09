# State

![what a peer keeps](state.svg)

## What to read

- One `mdp_peer` per remote address, held by `shared_ptr` in two maps of the `peer_table` (by address for
  received datagrams, by id for `send()`). The engine and the application find it there, so it outlives
  its removal from the table for as long as any of them holds it; `evicted` tells a holder that the record is gone.
- The window state machines hold the protocol's state. `sender_window` is what this context has sent to the peer:
  messages pending a confirmation (`pending_`, a ring indexed by id by default, an ordered map and set with
  `-Dsender_window=map`) and their deadlines in order of time; a message that is
  confirmed leaves it and nothing of it is kept. `receiver_window` is what the peer has sent
  here: the highest watermark, the ids accepted and still being confirmed (a record each in `ring_`, indexed by the id, made at the start for the span
  of the window (`memory.span`), with an id beyond its span in `far_`; the ring is also the duplicate test), partial
  reassemblies, and the lists and sets that say when the next entry or progress report is due. Neither window has a clock, a socket or a thread: the time is an
  argument and the result says what to send.
- Deadlines are not timers. Each is an element of an ordered set or the front of a list; the engine reads the front of each on
  every round and acts on what is due (`poll`, `take`, `expire`, `evict_if_idle`).
- The picture separates what the application touches (the producer lock `mtx`, the message slots it takes, the
  `send_queue` towards the engine, the message states), what is the engine's and is read or changed by others only under the engine lock, and the atomics.
- `sent_states` answers `message_state()` without a lock: the last `max_tracked_messages` ids each have a word that holds
  the state and which turn of the places the id is of, so that a late change of an id whose place a newer one has taken
  does nothing.

![what a context keeps](instance.svg)

- The context keeps the two queues toward the application, the datagram slots of both directions (the engine's), the
  structures a packet filter fills, and the timing storage, which exists only when the
  corresponding configuration key is on and is written with relaxed atomics or, for the message trace, under its own
  mutex.

## Where in the code

- `src/mdp/peer.h`: `mdp_peer`, `peer_table`, `send_queue`, `sent_states`, `out_queue`, `backlog`, `hello_due`, `peer_by_addr_`, `peer_by_id_`
- `src/mdp/peer.cc`: `get_or_create_peer`, `erase`, `evict_if_idle`, `collect_tx`, `observe`
- `src/mdp/sender_window.h`: `sender_window`, `pending_`, `block_deadlines_`, `emit_queue_`, `watermark_`
- `src/mdp/pending_store.h`: `sender_entry`, `pending_map`, `pending_ring`, `pending_`, `by_deadline_`, `ring_`, `far_`
- `src/mdp/receiver_window.h`: `receiver_window`, `pccmid_`, `ring_`, `far_`, `due_lists_`, `refused_`, `refused_by_due_`, `rasm_`, `expiry_`, `report_due_`, `reassembly_budget`
- `src/mdp/instance.h`: `rx_entry`, `delivery`, `events`, `impl`
- `src/mdp/states.h`: `message_states_table`, `queued`, `change`, `range`
- `src/mdp/queue.h`: `spsc_ring`, `ring_queue`
- `src/mdp/payload_memory.h`: `slot_pool`, `message_slots`, `delivery_blocks`
- `src/mdp/memory.h`: `memory_region`, `region_carver`, `bump_resource`, `node_pool`, `unit_pool`, `large_heap`, `peer_memory`
- `src/mdp/memory_plan.h`: `memory_plan`, `peer_layout`, `plan_memory`
- `src/mdp/instance_memory.h`: `instance_memory`
- `src/mdp/receiver.h`: `receiver_state`, `storage`, `held`
- `src/mdp/sender.h`: `sender_state`, `tx_tag`, `released`, `batch`, `batch_tags`
- `src/mdp/timing.h`: `latency_set`, `recovery_set`, `trace_ring`
- `src/mdp/filter.cc`: `loss_filter`
