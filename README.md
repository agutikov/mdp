# MDP — Message Delivery Protocol

A message-oriented transport over UDP for communication between components of distributed systems, as a C++23 library
for Linux (IPv4). The unit of transfer is a message, not a byte stream.

It is made first for many small, independent messages at a high rate (the reference case is random 4 KiB network disk
I/O), where loss slows communication but does not stop it. Goals, decisions, limitations and known defects:
[docs/specification.md](docs/specification.md). Measured figures: [docs/performance.md](docs/performance.md).

## What it does

- **Reliable messages.** Each is confirmed and retransmitted on its own and delivered at most once, in no particular
  order; the sender is told how it ended (`delivered`, `timeout`, ...). `delivered` means the peer's library holds it
  for the application.
- **Large messages** are cut into blocks of 1, 4 or 8 KiB, confirmed by a bitmap, retransmitted selectively and
  delivered whole. The block size bounds the message size (7.8 MiB at the default 1 KiB), and so does the memory limit.
- **Two sets of calls:** `send()` / `receive()` with buffers of the application's own, and batch calls that write and
  read in the library's memory.
- **Bounded memory.** A context takes all of `memory_limit` (default 1 GiB) when it is made and serves up to
  `max_peers` (default 64); what does not fit is refused ([docs/memory.md](docs/memory.md)).
- **One thread and one UDP socket per context**; a process can hold several. No mutable global state, and no failure of
  the library's thread ends the process.
- Statistics per instance and per peer (JSON, CSV), logging through spdlog, restart detection, a stop sequence that
  does not lose what was confirmed, and a packet filter for loss tests.

Not there: congestion control, authentication and encryption, ordering, request/response pairing, IPv6.

## Build

Requires Meson, Ninja, a C++23 compiler and these libraries (names are Debian's; Arch: `spdlog fmt glaze`):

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

`meson install -C build` installs the library, the public headers (`include/mdp/`) and `mdp.pc`, so another project
finds it with `pkg-config` or Meson's `dependency('mdp')`; as a Meson subproject the same call finds it. The options
`tests` and `examples` switch those off; the ones that change how the library works are in
[docs/options.md](docs/options.md).

## Use

```cpp
#include "mdp/context.h"

mdp::config cfg;         // or mdp::config::from_string("listen=127.0.0.1:9000")
cfg.listen = mdp::resolve("127.0.0.1", "9000");
mdp::context ctx(cfg);   // binds, takes its memory; throws std::system_error on failure
ctx.start();             // one thread, the engine
mdp::peer_id peer = ctx.connect(mdp::resolve("127.0.0.1", "9001"));
mdp::buffer payload(100);                      // raw bytes: mdp::buffer or a span
auto sent = ctx.send(peer, payload.cspan());   // sent.id, sent.status
// ...
ctx.stop();              // joins; the destructor does the same
```

The batch calls are in `mdp/batch.h` ([docs/api.md](docs/api.md#the-batch-calls)); complete programs in
[examples/](examples/README.md).

## Documentation and tests

[docs/README.md](docs/README.md) lists the pages in reading order. `meson test -C build` runs the unit, property and
integration tests, runs the examples and checks the generated documentation against its sources
([tests/](tests/README.md), [tools/](tools/README.md)); `--no-suite heavy` leaves out the long sweeps.

## License

GNU LGPL version 3: see `LICENSE`.
