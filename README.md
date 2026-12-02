# MDP — Message Delivery Protocol

A message-oriented transport over UDP for communication between components of
distributed systems. The unit of transfer is a message, not a byte stream.

This page describes what the code does today.

## What exists

- A C++23 library (`src/mdp/`, public headers in `include/mdp/`, described in
  [docs/api.md](docs/api.md); IPv4 only). One `mdp::context` is one instance: it owns a UDP
  socket, one receiver thread (`recvmmsg`), one sender thread (`sendmmsg`), the
  peer table and the counters. A process can hold several contexts on
  different ports; the library has no mutable global state. Failures in the
  library threads are reported to the owner of the context (`config::on_error`,
  `context::last_error()`), never by ending the process.
- Messaging API on the context: `connect`/`disconnect`/`blacklist`/`peers`,
  `send`/`send_batch` (one message to one or many peers, an id per peer),
  `receive`, `poll_events`, `message_state`, and a configuration with a string
  and a dictionary form ([docs/config-keys.md](docs/config-keys.md)).
- Counters and gauges per instance and per peer (`context::stats_snapshot()`),
  JSON and CSV output, and spdlog logging with a named logger per instance:
  [docs/statistics.md](docs/statistics.md).
- Peers are identified by UDP address; they are created by `connect()` or on
  the first packet from them.
- Each datagram carries a 20-byte header in network byte order: a 64-bit id with
  flags in the top byte, a size, a block sequence number and an optional CRC-32C of
  header and payload checked on receipt (`checksum=crc32c` turns it on, off by
  default); every datagram is validated against
  its length before use ([docs/protocol.md](docs/protocol.md)).
- Reliable delivery: the sender keeps and retransmits each message
  (exponential back-off, retry limit, then a `timeout` event); the receiver drops
  duplicates, confirms what it took in and what the application consumed, and
  queues messages for `receive()`; the watermark the sender announces is the
  highest id below every unconfirmed one ([docs/api.md](docs/api.md)).
- Messages larger than one block are cut into blocks of `block_size` (1, 4 or
  8 KiB; 1 KiB by default, MTU 1500; 4 and 8 KiB need MTU 9000), confirmed
  with one bitmap of all blocks, retransmitted selectively and reassembled by
  the receiver within `max_incomplete_messages`, `max_reassembly_bytes` and
  `reassembly_timeout`. The bitmap fits one datagram, which bounds
  `max_message_size`: 7.8, 127.2 or 510.5 MiB for the three block sizes
  ([docs/protocol.md](docs/protocol.md)).
- `mdp_peer` (`src/peer/`) is the load generator, receiver and verifier,
  written against the public headers: destinations with weights, message sizes
  (fixed, list, range, weighted mix), open-loop (deadline schedule) or closed-loop
  rate, `iops` and `bulk` profiles, uni-, bi-directional and request-response
  patterns, payload verification (duplicates, missing, damaged), seeded faults,
  CPU pinning, a drain phase and a JSON/CSV summary with a versioned schema
  ([docs/peer.md](docs/peer.md)).
- `examples/` holds an echo server and client written against the public
  headers only.

## What does not work yet

- There is no flow or congestion control: a message is sent as fast as the
  sender thread's per-round budget allows, and the sender holds every
  unconfirmed message in memory (bounded by `max_enqueued_messages`, not by
  bytes). A few percent of blocks are sent again without loss when the
  retransmission timeout is short against the round trip.
- An incomplete message that the receiver releases after `reassembly_timeout`
  ends as `timeout` at the sender (not delivered); the library warns at start
  when the timeout is short ([docs/protocol.md](docs/protocol.md)).
- The delivered confirmation is repeated a fixed number of times, so the
  `delivered_by_peer` event is best effort ([docs/api.md](docs/api.md)).
- `peer_start_heartbeat_timeout` and `max_confirmation_delay` are accepted and
  stored but not used ([docs/config-keys.md](docs/config-keys.md)).
- `stop()` is immediate; `stop(timeout)` drains first (see `context.h`).
- A peer that starts again on the same address is recognised by its incarnation (start time and process id, announced in every confirmation): the old state is dropped at once, messages still unconfirmed to the old run end as `peer_restarted` (outcome unknown), ids to it continue, and nothing is sent to a peer before it has answered the instance's incarnation ([docs/protocol.md](docs/protocol.md)). A datagram of the old run that is still on its way when the new run is recognised carries no incarnation and is taken as the new run's. If the clock of a restarted peer stepped back so that its new run looks older, its confirmations are dropped (`stale_incarnation`, warned) until the old state is evicted.
- IPv4 only.

## Build and run

Requires Meson, Ninja, a C++23 compiler and these libraries (names are
Debian's; Arch: `asio spdlog fmt cli11 glaze`):

| Library | Package | Used for |
| --- | --- | --- |
| Asio (standalone headers) | `libasio-dev` | sockets |
| spdlog with fmt | `libspdlog-dev` | logging; part of the public headers (`mdp::config::log`), so programs that use the library need it too |
| Glaze | `libglaze-dev` | JSON output (statistics, `mdp_peer` summary); needs C++23; not in the public headers |
| CLI11 | `libcli11-dev` | the `mdp_peer` command line; not in the public headers |

```
meson setup build
ninja -C build
build/src/peer/mdp_peer --expect-sources 1            # receiver: 0.0.0.0, first free port from 9000
build/src/peer/mdp_peer --dest 9000 --count 100000     # sender to it
build/src/peer/mdp_peer --help
```

```cpp
#include "mdp/context.h"

mdp::config cfg;         // or mdp::config::from_string("listen=127.0.0.1:9000")
cfg.listen = mdp::resolve("127.0.0.1", "9000");
mdp::context ctx(cfg);   // binds; throws std::system_error on failure
ctx.start();             // two threads
mdp::peer_id peer = ctx.connect(mdp::resolve("127.0.0.1", "9001"));
mdp::buffer payload(100);               // raw bytes: mdp::buffer or a span
auto sent = ctx.send(peer, payload.cspan());// sent.id, sent.status
// ...
ctx.stop();              // joins; the destructor does the same
```

## Documentation and tests

[docs/README.md](docs/README.md) lists the pages in reading order.
`./run_tests.sh` is the check that every statement above is held to: build,
format, unit, property, integration and peer scenario tests, ASan/UBSan and TSan
builds, the generators of `docs/config-keys.md`, `docs/stats-schema.json` and
`docs/peer-summary.md`. `meson test -C build --suite heavy` runs the long
sweeps. `peer.txt` holds the original design notes for the confirmation scheme.

## License

See `LICENSE`.
