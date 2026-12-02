# F-006 — Process-global state; load generator in the library

**Where.** `sock`, `io_context`, `rstate`, `sstate`, `peer_by_addr`,
`last_peer_id`, thread objects, `number_of_load_messages`. `sender_generate_load`
creates synthetic traffic inside the sender thread; `sstate.target_addr` is the
only destination.

**Consequence.** One instance per process, no unit tests of components, one
destination, and peers cannot be created before data is generated (code
comment at `mdp.cc:720`).

**Status: confirmed.** Output of `tools/witnesses/F-006/run.sh` (also `expected.txt`):

```
exported global data symbols present: sock, io_context, rstate, sstate, peer_by_addr, last_peer_id, number_of_load_messages, receiver_thread, sender_thread
exported global data symbols missing: none
first instance started
second instance in the same process: exception: open: Already open
source: the call that sets the destination also enables the generator: 840: sstate.gen_load = true;
public header declares a send-message function: no
```

Nine process-global objects are exported from the shared library; a second
`mdp_start_receiver` in the same process throws ("Already open"); no public call
sends an application message and the destination call turns the built-in
generator on. Kind: design limit.
