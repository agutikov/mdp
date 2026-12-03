# State

![what a peer keeps](state.svg)

## What to read

- One `mdp_peer` per remote address, held by `shared_ptr` in two maps of the `peer_table` (by address for
  received datagrams, by id for `send()`). Both library threads and the application find it there, so it outlives
  its removal from the table for as long as any of them holds it; `evicted` tells a holder that the record is gone.
- The window state machines hold the protocol's state. `sender_window` is what this context has sent to the peer:
  messages pending a received-confirmation (`pending_`), messages received but not yet delivered
  (`awaiting_`), and the deadlines of both as sets ordered by time. `receiver_window` is what the peer has sent
  here: the highest watermark, the ids accepted and still being confirmed (`confirmed_`, which is also the
  duplicate test), entries for delivered messages being repeated, partial reassemblies, and the sets that say
  when the next entry or progress report is due. Neither window has a clock, a socket or a thread: the time is an
  argument and the result says what to send.
- Deadlines are not timers. Each is an element of an ordered set; `mdp-send` reads the front of each set on every
  round and acts on what is due (`poll`, `take`, `expire`, `evict_if_idle`).
- Fields under `mtx`, atomics and fields that only `mdp-send` touches are separated in the picture; the atomics
  are what other threads read without the lock (for example `hello_due`, set by `mdp-recv` when a datagram shows the
  peer does not know this run, cleared by `mdp-send` when it prepares the confirmation).

![what a context keeps](instance.svg)

- The context keeps the two queues toward the application, the datagram slots of each thread (owned by that
  thread, no lock), the structures a packet filter fills, and the timing storage, which exists only when the
  corresponding configuration key is on and is written with relaxed atomics or, for the message trace, under its own
  mutex.

## Where in the code

- `src/mdp/peer.h`: `mdp_peer`, `peer_table`, `out_queue`, `tracked`, `backlog`, `hello_due`, `peer_by_addr_`, `peer_by_id_`
- `src/mdp/peer.cc`: `get_or_create_peer`, `erase`, `evict_if_idle`, `collect_tx`, `observe`
- `src/mdp/sender_window.h`: `sender_window`, `pending_`, `by_deadline_`, `block_deadlines_`, `emit_queue_`, `awaiting_`, `awaiting_by_deadline_`, `watermark_`
- `src/mdp/receiver_window.h`: `receiver_window`, `pccmid_`, `confirmed_`, `delivered_`, `refused_`, `refused_by_due_`, `by_due_`, `rasm_`, `expiry_`, `report_due_`, `reassembly_budget`
- `src/mdp/instance.h`: `rx_entry`, `rx_queue`, `events`, `impl`
- `src/mdp/receiver.h`: `receiver_state`, `storage`, `held`
- `src/mdp/sender.h`: `sender_state`, `tx_tag`, `released`, `batch`, `batch_tags`
- `src/mdp/timing.h`: `latency_set`, `recovery_set`, `trace_ring`
- `src/mdp/filter.cc`: `loss_filter`
