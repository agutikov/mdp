# Sketches of split architectures

Inputs of [P5-S5](../s5-decomposition-design.md) (thread-decomposition design), drawn in P4a-S1 from the code of the
current state ([docs/architecture/](../../../../docs/architecture/README.md) draws it in full). They are proposals: the
design stage decides and may redraw them. Sources are `dot` files, renderings are the `.svg` next to them with the
hash stamp (`tools/gen_diagrams.py` renders, `tools/gen_diagrams.py --check` verifies; diagram tooling is
[Q-015](../../../decisions/Q-015-diagram-tooling.md)). Scope boundary: [O-104](../../../owner-ledger.md): A to D and F
stay inside a context; E is the edge (several sockets on one port is still one context only if the library owns
the shards).

Common to all: the windows (`sender_window`, `receiver_window`) are pure state machines, so a split moves
*who calls them and under which lock*, not what they compute; the per-peer lock `mdp_peer::mtx` is the meeting
point of every variant; the default of any configuration key that selects a variant is today's layout.

| File | Option | What it changes | Threads, and what each touches | Locks and queues it needs |
| --- | --- | --- | --- | --- |
| [reference.svg](reference.svg) | today | nothing | `mdp-recv`: socket read, `rstate`, peer table, peer windows, `rx_queue`, events. `mdp-send`: socket write, `sstate`, peer table, windows, `out_queue`, events | `peer.mtx`, `peer_mutex_`, `rx_mutex`, `event_mutex`, budget mutex; no queue between the two threads |
| [a-receive-handler.svg](a-receive-handler.svg) | A | the receiver is cut in a drain thread and a handler thread, with a ring of datagram batches between | drain: socket read and the ring only. handler: everything `mdp-recv` did. `mdp-send` unchanged | the ring (SPSC; a wake-up when it was empty); `peer.mtx` is now met by handler, sender and application; stop and `quiescent()` must see the ring |
| [b-sharded-handlers.svg](b-sharded-handlers.svg) | B | A with N handlers; the drain thread routes by a hash of the source address, so one peer is always on one handler | drain also reads the source address of each datagram. handler h: the peers of shard h, their windows and reassembly; shared: `rx_queue`, events, budget, instance counters | N rings; `rx_mutex` with N producers (or one queue per handler merged by `receive()`); `peer_mutex_` only on creation (or a shard of the table per handler); no handler-handler contention on `peer.mtx` |
| [c-sender-split.svg](c-sender-split.svg) | C | the sender is cut in a scheduler (windows, deadlines, what to send) and a transmitter (slots, checksum, filter, `sendmmsg`) | scheduler: peer table, windows, `out_queue`, events; no socket. transmitter: socket write, `sstate`, held datagrams, peer counters | a bounded ring of send requests; the `EMSGSIZE` path crosses threads; a message is marked sent when handed over, not when on the wire (changes when its deadline starts) |
| [d-timer-thread.svg](d-timer-thread.svg) | D | the deadlines get a thread: it sleeps until the earliest due time instead of the sender polling every round | timer: due heap, peer windows (`poll`, `expire`, heartbeat, eviction). sender: transmits what is queued and what the timer prepared | `timer_mutex` + condvar and a due heap written by receiver, sender and application; a queue from timer to sender; the 1 ms sleep of the sender goes away; every deadline change notifies the timer |
| [e-reuseport.svg](e-reuseport.svg) | E | N sockets on one port (`SO_REUSEPORT`), N receivers, M senders sharded by peer | each receiver owns a socket and `rstate`; each sender owns `sstate` and a peer shard; shared: peer table, `rx_queue`, events, budget, counters | the receiver shard (kernel hash of the four-tuple) and the sender shard (peer id) of a peer are different threads, so `peer.mtx` is contended by two library threads; `rx_mutex` with N producers; per-thread counters instead of the instance atomics |
| [f-instances.svg](f-instances.svg) | F | several contexts per process on different ports; the application splits the peers | each context as today, nothing shared | none added; the cost is in the application (which port a peer talks to, summing statistics) and in memory per instance |

What each sketch leaves open (for the design stage, with the profiles): where the packet filter runs in A to C,
how `stop()` drains a ring, how `hello_due` and the incarnation hand-shake behave when the handler is behind,
and how the statistics (`recvmmsg_calls`, gauges) are kept per thread.
