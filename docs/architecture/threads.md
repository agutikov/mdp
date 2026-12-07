# Threads and locks

![threads of one context](threads.svg)

## What to read

- A context owns two threads, named in the process `mdp-recv` and `mdp-send`, started by `context::start` and
  joined by `context::stop`. Nothing else runs inside the library: no timer thread, and no thread runs the asio
  `io_context` (it only holds the socket handle). Everything else is the caller's own threads.
- `mdp-recv` waits in `recvmmsg` on the one UDP socket, and takes whatever is queued, up to `receiver_state::slots` datagrams per
  call (the key `receive_slots`). It handles each datagram where it stands: parse, find or create the peer, update that peer's windows under
  the peer lock, queue a message for the application, publish events. It sends nothing itself. With `receive_gather_pause`
  (off by default) it pauses before its next call while datagrams come fast.
- `mdp-send` runs rounds: evict idle peers, prepare the confirmations that are due, prepare the data and retransmissions that
  are due, then `sendmmsg`. A round that prepared something starts the next one at once. A round that prepared nothing waits in
  `sender_wake::wait` (`src/mdp/sender.h`) until work is published for the thread, and for one millisecond at most. Every
  deadline of the protocol (retransmission, confirmation back-off, heartbeat, reassembly timeout, idle eviction) is checked by
  this loop against ordered sets (see [state.md](state.md)), at the top of a round: one that falls due while the thread waits is met
  when the wait ends, at the latest after that millisecond, and an idle context wakes `mdp-send` once a millisecond.
- Whoever publishes work for `mdp-send` calls `sender_wake::notify` after publishing it: `send()` (after the message is queued),
  `mdp-recv` (once for each batch of datagrams it handled: confirmations owed, windows opened, a hello), `connect`, `reset_peer`,
  `begin_closing` and `request_stop`. A notification sets a flag (`pending_`); only when `mdp-send` is in the wait (`asleep_`) it
  also takes the mutex and signals the condition variable, one system call. `mdp-send` clears the flag at the top of every round,
  so a thread that is busy, or was notified and has not yet run, is not notified again. With the default of the key `send_wait`
  (`gather_by_rate`), when it sends datagrams faster than one in ten microseconds (and at least two between two waits) the wait is
  preceded by a pause of 200 microseconds in which no notification calls: what arrives meanwhile goes in one `sendmmsg` and one
  wake-up, and a request that is alone in flight, whose datagrams come at a longer interval, is sent as soon as it is queued. The
  other values of the key pause by another rule, never, or sleep in place of the wait ([options](../options.md)).
- The application sits on the other side of two queues: `rx_queue` (messages, woken by `rx_cv`) and `events`
  (woken by `event_cv`).
- `stop()` runs the stop sequence, then `request_stop` sets `stop_flag`, notifies `mdp-send` (which leaves its wait) and calls `shutdown` on the socket so that
  the blocked `recvmmsg` returns; both threads are joined; the socket is closed.
- Callbacks run on the thread that notices: `on_peer_restarted` on `mdp-recv` (or the caller's thread inside
  `reset_peer`), `on_peer_evicted` on `mdp-send`, `on_error` on whichever library thread failed. A packet filter runs
  on `mdp-recv` for received datagrams and on `mdp-send` for sent ones.

![locks of one context](locks.svg)

- Every mutex and condition variable is in the second picture with what it guards and who takes it. The only
  places where one of them is held while another is taken are the two red edges (`deliver()` locks `rx_mutex`
  while the peer lock is held, and the windows reserve and release reassembly memory in the budget under the peer
  lock) and, with `payload_pool_bytes`, a leaf of the free lists taken where a payload is let go under a lock. The order is written at the top of `src/mdp/peer.h`.
- The per-peer lock is the one both library threads and the application meet at; the instance-wide queues have their
  own mutexes so that `receive()` and `poll_events()` never take a peer lock while holding them.

## Where in the code

- `src/mdp/context.cc`: `start`, `stop`, `place_thread`, `request_stop`, `fail`, `quiescent`, `begin_closing`, `drop_unread`, `push_event`, `deliver`
- `src/mdp/receiver.cc`: `receiver_thread_loop`, `receiver_thread_task`, `handle_rcvd_msgs`, `receive_gather`, `release_held`, `filter_rx`, `handle_datagram`, `peer_for`
- `src/mdp/sender.cc`: `sender_thread_loop`, `sender_thread_task`, `sender_evict_idle_peers`, `sender_prepare_service_messages`, `sender_prepare_data_messages`, `sender_send_messages`, `sender_wait`, `sender_build_batch`
- `src/mdp/messaging.cc`: `queue_one`, `receive`, `poll_events`
- `src/mdp/sender.h`: `sender_wake`, `pending_`, `asleep_`, `max_idle_wait`, `sender_gathers`
- `src/mdp/instance.h`: `rx_mutex`, `rx_cv`, `rx_drained_cv`, `event_mutex`, `event_cv`, `lifecycle_mutex`, `error_mutex`, `stop_flag`
- `src/mdp/peer.h`: `mtx`, `peer_mutex_`, `hello_due`
- `src/mdp/receiver_window.h`: `reassembly_budget`
- `src/mdp/timing.h`: `trace_ring`
- `src/mdp/payload_pool.cc`: `shared_list`, `thread_lists`, `pooled_copy`, `release_block`
- `src/mdp/filter.cc`: `loss_filter`
