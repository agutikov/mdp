# F-006 — Process-global state; load generator in the library

**Where.** `sock`, `io_context`, `rstate`, `sstate`, `peer_by_addr`,
`last_peer_id`, thread objects, `number_of_load_messages`. `sender_generate_load`
creates synthetic traffic inside the sender thread; `sstate.target_addr` is the
only destination.

**Consequence.** One instance per process, no unit tests of components, one
destination, and peers cannot be created before data is generated (code
comment at `mdp.cc:720`).
