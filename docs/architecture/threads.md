# Threads and locks

![threads of one context](threads.svg)

## What to read

- A context owns one thread, named in the process `mdp-engine`, started by `context::start` and joined by `context::stop`.
  It owns the socket and the protocol state of every peer. Nothing else runs inside the library: no timer thread, and no
  thread runs the asio `io_context` (it only holds the socket handle). Everything else is the caller's own threads.
- One turn of the loop is: one `recvmmsg` that does not wait and takes up to `receiver_state::slots` datagrams (the key
  `receive_slots`), the handling of those datagrams, and a round of sends. A round runs when something arrived, was published
  by the application or was sent by the round before, and in any case a millisecond after the last one; every deadline of the
  protocol (retransmission, confirmation back-off, heartbeat, reassembly timeout, idle eviction) is checked there against
  ordered sets (see [state.md](state.md)). A receive call that brings many datagrams (`datagrams_between_sends`) is
  interrupted by rounds, so that confirmations and data leave while the rest is handled.
- With nothing to do the engine waits (`config::engine_idle`, `config::engine_spin`): by default it goes on looking for the
  spin time, yielding at each turn (`spin_yield`), then sleeps in `ppoll` on the socket and on an event descriptor (`engine_wake`), for one millisecond at most.
  Whoever publishes work calls `engine_wake::notify` after publishing it: `send()`, `connect`, `reset_peer`, `begin_closing`,
  `request_stop` and a `receive()` that releases held confirmations. A notification sets a flag; only when the engine is in
  the sleep does it also write the event descriptor, one system call. A datagram that arrives ends the sleep by itself.
- With the default of the key `send_wait` (`gather_by_rate`), when data datagrams leave faster than one in ten microseconds
  the engine holds further data back for `send_wait_pause`, unless a full round of them is already waiting: what is queued
  meanwhile goes in one `sendmmsg`, and a request that is alone in flight is sent as soon as it is queued. Received datagrams,
  confirmations and heartbeats are not delayed. The other values of the key gather by another rule or never
  ([options](../options.md)). With `receive_gather_pause` (20 microseconds by default) the engine makes no further receive
  call for that long when many data datagrams of 2 KiB or less come fast, so that one call takes more of them.
- The application sits on the other side of queues with one producer and one consumer at a time: a send queue per peer
  (the application to the engine), `delivery` (messages) and `events` (the engine to the application). A thread in
  `receive()` or `poll_events()` goes on looking for the spin time and then sleeps (`sleepers`); the engine wakes sleepers
  once per turn, and only when there are some.
- `stop()` runs the stop sequence, then `request_stop` sets `stop_flag`, seals the send queues, wakes the engine and the
  sleeping application threads and calls `shutdown` on the socket; the engine is joined; the socket is closed. The seal is
  a flag set under the producer lock of every peer (and of every record made afterwards): a `send()` that was running either
  queued its message before it, and the message has an outcome, or is told `stopped`.
- Callbacks run on the thread that notices: `on_peer_restarted` on `mdp-engine` (or the caller's thread inside
  `reset_peer`), `on_peer_evicted` and `on_error` on `mdp-engine`, all of them with the engine lock let go, so that a
  callback may call into the context. A packet filter runs on `mdp-engine` for both directions.

![locks of one context](locks.svg)

- Every mutex and condition variable is in the second picture with what it guards and who takes it. The engine holds the
  engine lock while it works, never while it receives or waits; a call that reads or changes protocol state
  (`stats_snapshot`, `reset_peer`, a refusal by `connect`, the stop sequence) takes it for the time of the call, and the
  engine lets those who wait in before it takes the lock again. `send()`, `receive()`, `poll_events()`, `message_state()`
  and `message_states()` never take it.

## Where in the code

- `src/mdp/engine.cc`: `engine_loop`, `engine_turn`, `engine_idle`
- `src/mdp/engine.h`: `engine_lock`, `visit`, `outside`
- `src/mdp/context.cc`: `start`, `stop`, `place_thread`, `request_stop`, `fail`, `quiescent`, `begin_closing`, `drop_unread`, `push_event`, `deliver`
- `src/mdp/receiver.cc`: `receive_step`, `handle_rcvd_msgs`, `receive_gather`, `release_held`, `filter_rx`, `handle_datagram`, `peer_for`
- `src/mdp/sender.cc`: `send_round`, `sender_evict_idle_peers`, `sender_prepare_service_messages`, `sender_prepare_data_messages`, `sender_send_messages`, `sender_gather`, `sender_build_batch`
- `src/mdp/messaging.cc`: `queue_one`, `receive`, `poll_events`, `wait_for_work`
- `src/mdp/wake.h`: `engine_wake`, `sleepers`, `spin_yield`, `pending_`, `asleep_`
- `src/mdp/sender.h`: `max_idle_wait`, `sender_gathers`
- `src/mdp/instance.h`: `delivery`, `events`, `rx_drained_cv`, `lifecycle_mutex`, `error_mutex`, `stop_flag`, `wake_consumers`
- `src/mdp/peer.h`: `mtx`, `sealed`, `seal`, `send_queue`, `peer_mutex_`, `hello_due`
- `src/mdp/queue.h`: `spsc_ring`
- `src/mdp/states.h`: `message_states_table`
- `src/mdp/receiver_window.h`: `reassembly_budget`
- `src/mdp/timing.h`: `trace_ring`
- `src/mdp/filter.cc`: `loss_filter`
