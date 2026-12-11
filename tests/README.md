# Tests

`meson test -C build --no-suite heavy` runs them; `--suite heavy` runs the long sweeps. A test's `meson` name is its
file name without `test_` and `.cc` (`test_stop.cc` is `stop_sequence`). Each file begins with what it checks. The
reference for delivery is [oracle/](oracle/README.md).

## Public interface

| File | What it checks |
| --- | --- |
| `test_api.cc` | the messaging calls: peers and pinning, `send`, `send_batch`, `receive`, events, states, errors, threads |
| `test_batch.cc` | the batch calls: returns, outcomes of `completed()`, ownership across restart, eviction, stop and the end of the context |
| `test_blocklists.cc` | messages of several blocks as lists of blocks: worked examples, refusals, the oracle under loss and restarts |
| `test_buffer.cc` | `mdp::buffer`: ownership, copy, resize |
| `test_config.cc` | the string and dictionary forms of the configuration: round trips, the key list, bad input |
| `test_instances.cc` | two contexts exchange messages over loopback, each exactly once |
| `test_lifecycle.cc` | `start` and `stop`, and a soak of many contexts |
| `test_stop.cc` | the stop sequence: closing, the closing notice, the linger, the application's drain, invariance under faults |
| `test_send_seal.cc` | `send()` racing `stop()`: every accepted message has an outcome |
| `test_errors.cc` | fatal system-call errors reach the owner of the context (defines `sendmmsg` and `recvmmsg`) |
| `test_stress.cc` | many application threads on two contexts, with a stop at a random time |
| `test_logging.cc` | log levels, line format, per-instance loggers |

## Delivery under faults, large messages

| File | What it checks |
| --- | --- |
| `test_reliable.cc` | reliable delivery without loss: waiting, retransmission, timeout, eviction |
| `test_lossy.cc` | reliable delivery under seeded loss, duplication and reordering |
| `test_large.cc` | messages larger than one block under loss, duplication and reordering, over sizes and block sizes |
| `test_large_invariance.cc` | the same bytes arrive across block sizes, with and without loss |
| `test_size_model.cc` | sizes up to the maximum of each block size, with the bitmap in one datagram |
| `test_reassembly.cc` | reassembly limits and malformed blocks sent by a raw socket; a flood stays bounded |
| `test_restart.cc` | a peer that starts again on the same address is a new run |
| `test_options.cc` | every option of `docs/options.md` at each setting gives the same answer |
| `test_sizes.cc` | the sizing keys at work, and the same answer at their smallest, middle and largest values |
| `test_oracle.cc` | the oracle itself, with a receive recorded before or after its send |

## Wire, windows and pacing

| File | What it checks |
| --- | --- |
| `test_wire.cc` | the wire format on fixed byte vectors, round trips, parsing rules |
| `test_malformed.cc` | malformed datagrams are counted by reason, dropped, never read past or confirmed |
| `test_windows.cc` | scripted sequences of the sender and receiver windows |
| `test_blocks.cc` | block arithmetic, wire forms, reassembly, selective retransmission |
| `test_properties.cc` | seeded sequences of the two windows over a simulated network, with invariants |
| `test_sender_window.cc` | the `map` and `ring` forms of the sender window's records behave the same |
| `test_receiver_window.cc` | the receiver window against a reference made of `std::map` and `std::set` |
| `test_pacing.cc` | the pacing and repair rules, with computed counts |
| `test_overflow.cc` | `confirmations_overflow` is reported, and a sender stays within the receiver's window |
| `test_peer_record.cc` | a peer record driven directly: eviction races, a peer that never answers |
| `test_send_order.cc` | the order of datagrams within a round: small messages between the blocks of large ones |

## Data path and system

| File | What it checks |
| --- | --- |
| `test_data_path.cc` | nothing is allocated after the start; slots and blocks come back from every end |
| `test_memory_plan.cc` | the division of `memory_limit`, the examples of `docs/memory.md`, refusals |
| `test_copies.cc` | `stats.copies` counted exactly through every pair of calls |
| `test_segmentation.cc` | `UDP_SEGMENT` and `UDP_GRO`: the kernel's rules, and the same messages either way |
| `test_mtu.cc` | never fragmented: size check, don't-fragment, the MTU source, `EMSGSIZE` |
| `test_wake.cc` | `engine_wake`: a notification is never lost |
| `test_filter.cc` | the corruption mode of `loss_filter`, and the thread placement keys |

## Statistics

| File | What it checks |
| --- | --- |
| `test_stats.cc` | counters counted once; JSON and CSV output |
| `test_stats_poll.cc` | statistics polled while sending: counters never go back |
| `test_timing.cc` | latency histograms and the message trace, the concurrent histogram |
| `test_timing_alloc.cc` | the timing code allocates nothing |
| `test_recovery.cc` | recovery distributions with a made-up clock and scripted faults |
| `test_smoke.cc` | that a test builds and runs |

## Helpers and scripts

| File | What it is |
| --- | --- |
| `meson.build` | the list of tests, their timeouts and the heavy suite |
| `check.h` | assertion macros of the test programs |
| `lossy_harness.h` | two contexts exchanging through seeded filters, held to the oracle |
| `load_generator.h` | synthetic traffic through the public interface |
| `raw_packets.h` | builds datagrams for tests that talk to a context through a plain socket |
| `peer_world.h` | the memory of an instance for tests that make peer records directly |
| `block_table.h` | hands a lone receiver window's block table to a test as bytes |
| `reference_receiver_window.h` | the `std::map` and `std::set` reference of `test_receiver_window.cc` |
| `count_new.h` | a counting replacement of `operator new` and `delete` |
| `check_stats_output.py` | checks the JSON and CSV output of `test_stats` against `docs/stats-schema.json` |
| `mutation_copies.py` | in a `-Dmutations=true` build, `test_copies` must fail with a copy added on purpose |
| `oracle/` | the reference every delivery test is held to ([oracle/README.md](oracle/README.md)) |
| `diagrams/` | the test of `tools/gen_diagrams.py` ([diagrams/README.md](diagrams/README.md)) |
