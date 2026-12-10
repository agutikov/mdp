# Documentation

Read in this order. Pages marked *generated* are produced from the source by a
generator that the tests check; edit the generator, not the page.

| # | Page | For | Content |
| --- | --- | --- | --- |
| 1 | [protocol.md](protocol.md) | what and why | wire format, packet kinds, reliability, validation, large messages |
| 2 | [api.md](api.md) | user of the library | contexts, peers, send and receive, the batch calls, events, threads, behaviour of the data path |
| 3 | [memory.md](memory.md) | user of the library | what is taken at the start (`memory_limit`, `max_peers`), how it is divided, what is refused and how, what still allocates |
| 4 | [config-keys.md](config-keys.md) | user of the library | every configuration key, default and state (*generated* by `tools/gen_config_docs.py`) |
| 5 | [options.md](options.md) | user of the library | the ways of doing the same work that can be chosen, by configuration key or build option |
| 6 | [statistics.md](statistics.md) | user of the library | counters, gauges, logging, JSON and CSV output |
| 7 | [stats-schema.json](stats-schema.json) | tools | schema of the statistics output (*generated* by `tools/gen_stats_schema.py`) |
| 8 | [../examples/README.md](../examples/README.md) | user of the library | programs written against the public headers, each split into the file that shows the library's use and the boilerplate around it; every one has a test that runs it |
| 9 | [architecture/README.md](architecture/README.md) | implementation | how a context is built: [threads and locks](architecture/threads.md), [the way of a datagram](architecture/datapath.md), [per-peer and per-context state](architecture/state.md), [a message and its confirmations](architecture/sequence.md), as pictures (`dot` sources with stamped renderings) with the source files and functions each one rests on; [the inventory](architecture/inventory.md) of every thread, queue, map, mutex and condition variable of `src/mdp/` (*generated* by `tools/gen_diagrams.py`, which also renders the pictures and checks the pages) |

The sources are the reference for the implementation: `include/mdp/` (documented
headers), `src/mdp/` (library), `tests/` (each test file begins
with what it checks), [`examples/`](../examples/README.md).
