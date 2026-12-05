# Threads and locks

![threads of one context](threads.svg)

## What to read

- A context owns two threads, named in the process `mdp-recv` and `mdp-send`, started by `context::start` and
  joined by `context::stop`. Nothing else runs inside the library: no timer thread, and no thread runs the asio
  `io_context` (it only holds the socket handle). Everything else is the caller's own threads.
- `mdp-recv` waits in `recvmmsg` on the one UDP socket, and takes whatever is queued, up to `receiver_state::slots` datagrams per
  call (the key `receive_slots`). It handles each datagram where it stands: parse, find or create the peer, update that peer's windows under
  the peer lock, queue a message for the application, publish events. It sends nothing itself.
- `mdp-send` never waits on a condition. It runs rounds: evict idle peers, prepare the confirmations that are due,
  prepare the data and retransmissions that are due, then `sendmmsg`. A round that prepared nothing sleeps one
  millisecond (`sleep_for(1ms)`); a round that prepared something starts the next one at once. Every deadline of the protocol
  (retransmission, confirmation back-off, heartbeat, reassembly timeout, idle eviction) is checked by this loop
  against ordered sets (see [state.md](state.md)).
- The application sits on the other side of two queues: `rx_queue` (messages, woken by `rx_cv`) and `events`
  (woken by `event_cv`). `send()` does not wake `mdp-send`: it enqueues under the peer lock and the next round finds
  the message.
- `stop()` runs the stop sequence, then `request_stop` sets `stop_flag` and calls `shutdown` on the socket so that
  the blocked `recvmmsg` returns; both threads are joined; the socket is closed.
- Callbacks run on the thread that notices: `on_peer_restarted` on `mdp-recv` (or the caller's thread inside
  `reset_peer`), `on_peer_evicted` on `mdp-send`, `on_error` on whichever library thread failed. A packet filter runs
  on `mdp-recv` for received datagrams and on `mdp-send` for sent ones.

![locks of one context](locks.svg)

- Every mutex and condition variable is in the second picture with what it guards and who takes it. The only
  places where one of them is held while another is taken are the two red edges: `deliver()` locks `rx_mutex`
  while the peer lock is held, and the windows reserve and release reassembly memory in the budget under the peer
  lock. The order is written at the top of `src/mdp/peer.h`.
- The per-peer lock is the one both library threads and the application meet at; the instance-wide queues have their
  own mutexes so that `receive()` and `poll_events()` never take a peer lock while holding them.

## Where in the code

- `src/mdp/context.cc`: `start`, `stop`, `place_thread`, `request_stop`, `fail`, `quiescent`, `begin_closing`, `drop_unread`, `push_event`, `deliver`
- `src/mdp/receiver.cc`: `receiver_thread_loop`, `receiver_thread_task`, `handle_rcvd_msgs`, `release_held`, `filter_rx`, `handle_datagram`, `peer_for`
- `src/mdp/sender.cc`: `sender_thread_loop`, `sender_thread_task`, `sender_evict_idle_peers`, `sender_prepare_service_messages`, `sender_prepare_data_messages`, `sender_send_messages`, `sender_build_batch`
- `src/mdp/messaging.cc`: `queue_one`, `receive`, `poll_events`
- `src/mdp/instance.h`: `rx_mutex`, `rx_cv`, `rx_drained_cv`, `event_mutex`, `event_cv`, `lifecycle_mutex`, `error_mutex`, `stop_flag`
- `src/mdp/peer.h`: `mtx`, `peer_mutex_`, `hello_due`
- `src/mdp/receiver_window.h`: `reassembly_budget`
- `src/mdp/timing.h`: `trace_ring`
- `src/mdp/filter.cc`: `loss_filter`
