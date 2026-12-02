# P1-S5 — Library API; synthetic traffic leaves the library

**Goal.** A small, documented C++ API covering what the owner listed
(`../../ideas/…`, former `TODO.md` "Interface"): sending, receiving, confirmations,
configuration and lifecycle. Behaviour of the data path is still the original
(unreliable data) until S6.

## API surface (names illustrative; final in `include/mdp/`)

| Area | Operations |
| --- | --- |
| Lifecycle | `context(config)`, `start()`, `stop()`, `stats_snapshot()` |
| Peers | `connect(endpoint) → peer_id` (pinned, not evicted), `disconnect`, `blacklist`, `peers(filter: active\|connected\|all)`, peer stats |
| Send | `send(peers[], span<const byte>) → msg_id` — one message to one or many peers; batch form `send_batch(...)`; payload is copied once into library-owned storage (the iovec/refcount buffer is later work) |
| Receive | `receive(batch_out, max) → n` of `{peer, msg_id, payload}`; blocking-with-timeout and polling forms |
| Completions | `poll_events(out, max)`: `received_by_peer`, `delivered_by_peer`, `timeout` per `{peer, msg_id}` |
| State | `message_state(peer, msg_id)`, by id list, all for a peer |
| Config | timings (`peer_start_heartbeat_timeout`, `peer_heartbeat_delay`, `peer_heartbeat_timeout`, `max_confirmation_delay`, `packet_retransmission_timeout`, retry limit), sizes (`max_message_size`, `min/max_packet_size`), resources (`max_enqueued_messages`, `max_enqueued_packets`), socket buffer sizes, filter hook (O-002), from dict/string |

Thread-safety: all calls callable from any thread (simple mutexes and
`std::deque`/`std::list`, per Q-002). Events and received messages are
consumed by the application; never invoked on library threads.

## Work

1. Define types and the config struct; `config::from_string/dict` + `to_string`
   (round-trip tested).
2. Implement send/receive/events/state over the existing sender and receiver
   state (completions that depend on S6 return not-yet-possible states; the
   API shape is final here).
3. Move `sender_generate_load`, `number_of_load_messages`, `_payload` and
   `target_addr` out of the library into `src/peer/`; the peer generates load
   through `send()` only.
4. Headers documented (doxygen-style comments, no plan ids); `examples/` with a
   minimal echo pair that builds in the gate.

## Exit criteria

- Library contains no traffic generation (grep check in the gate).
- Example pair and `mdp_peer` use only public headers (the build links the
  peer against an installed-style include dir containing only `include/`).
- Unit tests: config round-trip; lifecycle (start/stop/start); peer pinning
  and eviction hooks (eviction body in S6); one message to N peers produces N
  independent ids/events.
- Invariance: S2 scenario reproduced through the public API (peer generating
  via `send()`) gives the same final counters as the pre-S5 build.

## Sweeps after the last edit

S2 scenario, gate, example binaries run once.
