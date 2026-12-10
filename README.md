# MDP — Message Delivery Protocol

A message-oriented transport over UDP for communication between components of
distributed systems. The unit of transfer is a message, not a byte stream.

This page states the protocol's goals and describes what the code does today.

## Goals

In priority order:

1. **Many small, independent messages, reliably, at the highest rate.** The
   reference case is random 4 KiB network disk I/O: requests and answers, many
   in flight at once.
2. **Loss slows communication, never stops it.** Only lost packets are sent
   again; what has arrived is delivered without waiting for them.
3. **Acceptable bytes per second.** Not the main goal: TCP can do better in
   ideal conditions.
4. **Message sizes that applications need:** 4 MiB on home and office networks
   (MTU 1500), 64-256 MiB on server networks (MTU 9000).
5. **Messages, not byte streams:** the application sends and receives
   ready-to-use messages.
6. **Clusters:** software-defined storage, databases, distributed
   data-intensive applications.

## Where the code stands against the goals

| Goal | Met today | Not yet |
| --- | --- | --- |
| 1 | Messages are independent: none waits for another, each is confirmed and retransmitted on its own; datagrams go in batches (`sendmmsg`/`recvmmsg`). A 4 KiB message is one datagram with 4 KiB blocks (MTU 9000), four with 1 KiB blocks (MTU 1500). | The cost per message limits the rate: each message is its own buffer and is handled alone from `send()` to its outcome. One context runs its protocol on one thread. A 4 KiB block plus an application header no longer fits one datagram. |
| 2 | Only missing messages and blocks are sent again; a complete message is delivered at once, whatever is still missing elsewhere. A lost datagram is sent again as soon as later ones are confirmed; a receiver whose application is behind holds its confirmations, which stops its senders instead of dropping. | The retransmission timeout is fixed (`packet_retransmission_timeout`, doubling up to `max_backoff_doublings` = 6 times, so 64 times as long), not derived from the round trip. A datagram with nothing after it, and one lost twice, wait for that timer. New messages wait while the ids from the oldest unconfirmed message to the last one sent span `max_enqueued_packets`. No congestion control: the limit in flight is a fixed number per peer, which a slow link or many senders to one socket can still exceed. |
| 3 | Blocks of 1, 4 and 8 KiB; selective retransmission of blocks. Equal datagrams to one peer go to the kernel as one message that it cuts again (`UDP_SEGMENT`, `send_segmentation`, for messages up to `send_segmentation_max_message`), and joined datagrams can be taken as one message (`UDP_GRO`, `receive_coalescing`). | A larger message is a list of blocks: every datagram is sent from the block itself, and `claim_message()` / `take()` move it with no copy by the library but the placement of each received datagram (`stats.copies`). |
| 4 | Largest message 7.8 MiB with 1 KiB blocks, 127.2 MiB with 4 KiB, 510.5 MiB with 8 KiB: 4 MiB fits at MTU 1500, 256 MiB needs 8 KiB blocks. | Reassembly memory is bounded for all peers together (`max_reassembly_bytes`, by default four times the largest message), not per peer; the sender's memory is bounded in messages, not bytes. |
| 5 | `send` and `receive` take whole messages; the payload is an `mdp::buffer`. | No request/response pairing: the application matches answers to requests itself. |
| 6 | Several contexts per process, each on its own port; statistics per peer; a datagram larger than the MTU is an error, never fragmented (the MTU is checked per peer). | Any datagram from a new address creates a peer (no admission, no authentication); IPv4 only; the path MTU is read, not discovered: a path that shrinks later ends that peer's messages with an error. |

## What exists

- A C++23 library (`src/mdp/`, public headers in `include/mdp/`, described in
  [docs/api.md](docs/api.md); IPv4 only). One `mdp::context` is one instance: it owns a UDP
  socket, one thread (the engine: `recvmmsg`, the protocol, `sendmmsg`), the
  peer table and the counters. A process can hold several contexts on
  different ports; the library has no mutable global state. Failures in the
  engine thread are reported to the owner of the context (`config::on_error`,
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
  duplicates, confirms what it took in, and queues messages for `receive()`; the
  watermark the sender announces is the highest id below every unconfirmed one
  ([docs/api.md](docs/api.md)). A limit of datagrams in flight, early
  retransmission and confirmations held for a slow application pace the stream
  ([docs/protocol.md](docs/protocol.md), "Pacing and repair").
- Messages larger than one block are cut into blocks of `block_size` (1, 4 or
  8 KiB; 1 KiB by default, MTU 1500; 4 and 8 KiB need MTU 9000; a datagram
  larger than the MTU is an error, never fragmented), confirmed
  with one bitmap of all blocks, retransmitted selectively and reassembled by
  the receiver within `max_incomplete_messages`, `max_reassembly_bytes` and
  `reassembly_timeout`. The bitmap fits one datagram, which bounds
  `max_message_size`: 7.8, 127.2 or 510.5 MiB for the three block sizes
  ([docs/protocol.md](docs/protocol.md)).
- `examples/` holds example programs written against the public headers only
  ([examples/README.md](examples/README.md)): an echo pair, a terminal chat, and
  a server and load generator for 4 KiB reads and writes of a mapped file, a stream and a file copy over the batch calls.

## What does not work yet

- There is no congestion control and no window the receiver advertises: the limit
  in flight (`max_datagrams_in_flight`) is fixed, and the sender holds every
  queued and unconfirmed message in memory (bounded by `max_enqueued_messages` per
  peer, not by bytes: a message larger than a datagram takes its size). Nothing bounds
  the memory of all peers together, and what the data path has taken it keeps
  ([docs/api.md](docs/api.md), "Sending and receiving"). A few percent of blocks are sent again without loss when the
  retransmission timeout is short against the round trip.
- An incomplete message that the receiver releases after `reassembly_timeout`
  ends as `timeout` at the sender (not delivered); the library warns at start
  when the timeout is short ([docs/protocol.md](docs/protocol.md)).
- The event and state `delivered` mean the message is in the peer's application memory and the
  sender may release its buffer; they do not say the peer's application called `receive()`
  ([docs/api.md](docs/api.md)).
- `peer_start_heartbeat_timeout` and `max_confirmation_delay` are accepted and
  stored but not used ([docs/config-keys.md](docs/config-keys.md)).
- `stop()` is immediate; `stop(timeout)` runs the stop sequence: new peers and message ids are refused, what was confirmed is finished and reaches `receive()`, the rest is dropped and counted at the timeout (see "Stopping" in [docs/api.md](docs/api.md)).
- A peer that starts again on the same address is recognised by its incarnation (start time and process id, announced in every confirmation): the old state is dropped at once, messages still unconfirmed to the old run end as `peer_restarted` (outcome unknown), ids to it continue, and nothing is sent to a peer before it has answered the instance's incarnation ([docs/protocol.md](docs/protocol.md)). A datagram of the old run that is still on its way when the new run is recognised carries no incarnation and is taken as the new run's. If the clock of a restarted peer stepped back so that its new run looks older, its confirmations are dropped (`stale_incarnation`, warned) until the old state is evicted.
- IPv4 only.

## Build

Requires Meson, Ninja, a C++23 compiler and these libraries (names are
Debian's; Arch: `spdlog fmt glaze`):

| Library | Package | Used for |
| --- | --- | --- |
| spdlog with fmt | `libspdlog-dev` | logging; part of the public headers (`mdp::config::log`), so programs that use the library need it too |
| Glaze | `libglaze-dev` | JSON output of the statistics; needs C++23; not in the public headers |
| CLI11, optional | `libcli11-dev` (Arch `cli11`) | the command lines of the examples; header-only; without it no example is built |
| FTXUI, optional | `libftxui-dev` (Arch `ftxui`) | the screen of the chat example's client; without it that client is not built |

```
meson setup build
ninja -C build
meson test -C build --no-suite heavy
build/examples/echo/echo_server 127.0.0.1 9000 1 &     # receives one message and answers it
build/examples/echo/echo_client 127.0.0.1 9000 1       # the other examples: examples/README.md
```

`meson install -C build` installs the library, the public headers (`include/mdp/`)
and `mdp.pc`, so another project finds it with `pkg-config` or Meson's
`dependency('mdp')`; as a Meson subproject the same call finds it. The options
`tests` and `examples` switch those off; the ones that change how the library works are
in [docs/options.md](docs/options.md).

## Use

```cpp
#include "mdp/context.h"

mdp::config cfg;         // or mdp::config::from_string("listen=127.0.0.1:9000")
cfg.listen = mdp::resolve("127.0.0.1", "9000");
mdp::context ctx(cfg);   // binds; throws std::system_error on failure
ctx.start();             // one thread, the engine
mdp::peer_id peer = ctx.connect(mdp::resolve("127.0.0.1", "9001"));
mdp::buffer payload(100);               // raw bytes: mdp::buffer or a span
auto sent = ctx.send(peer, payload.cspan());// sent.id, sent.status
// ...
ctx.stop();              // joins; the destructor does the same
```

For many small messages there are batch calls beside these, which write and read in the
library's memory (`mdp/batch.h`; [docs/api.md](docs/api.md#the-batch-calls), [examples/stream/](examples/stream/)).

## Documentation and tests

[docs/README.md](docs/README.md) lists the pages in reading order.
`meson test -C build` runs the unit, property and integration tests of the
library, runs the examples and checks the generated documentation
(`docs/config-keys.md`, `docs/stats-schema.json`, the pictures of
`docs/architecture/`) against its sources; `--no-suite heavy` leaves out the
long sweeps.

## License

GNU LGPL version 3: see `LICENSE`.
