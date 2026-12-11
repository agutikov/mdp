# Documentation

Read in this order. Pages marked *generated* are produced from the source by a
generator that the tests check; edit the generator, not the page.

| # | Page | For | Content |
| --- | --- | --- | --- |
| 1 | [specification.md](specification.md) | what and why | goals, decisions and their reasons, what the tests hold, defaults, non-goals, limitations and known defects |
| 2 | [protocol.md](protocol.md) | what and why | wire format, packet kinds, reliability, validation, large messages |
| 3 | [api.md](api.md) | user of the library | contexts, peers, send and receive, the batch calls, events, threads, behaviour of the data path |
| 4 | [memory.md](memory.md) | user of the library | what is taken at the start (`memory_limit`, `max_peers`), how it is divided, what is refused and how, what still allocates |
| 5 | [config-keys.md](config-keys.md) | user of the library | every configuration key, default and state (*generated* by `tools/gen_config_docs.py`) |
| 6 | [options.md](options.md) | user of the library | the ways of doing the same work that can be chosen, by configuration key or build option |
| 7 | [statistics.md](statistics.md) | user of the library | counters, gauges, logging, JSON and CSV output |
| 8 | [stats-schema.json](stats-schema.json) | tools | schema of the statistics output (*generated* by `tools/gen_stats_schema.py`) |
| 9 | [performance.md](performance.md) | user of the library | measured performance |
| 10 | [../examples/README.md](../examples/README.md) | user of the library | programs written against the public headers, each split into the file that shows the library's use and the boilerplate around it; every one has a test that runs it |
| 11 | [architecture/README.md](architecture/README.md) | implementation | how a context is built: [threads and locks](architecture/threads.md), [the way of a datagram](architecture/datapath.md), [per-peer and per-context state](architecture/state.md), [a message and its confirmation](architecture/sequence.md), as pictures (`dot` sources with stamped renderings) with the source files and functions each one rests on; [the inventory](architecture/inventory.md) of every thread, queue, map, mutex and condition variable of `src/mdp/` (*generated* by `tools/gen_diagrams.py`, which also renders the pictures and checks the pages) |

The sources are the reference for the implementation: `include/mdp/` (documented
headers), `src/mdp/` (library), [`tests/`](../tests/README.md) (each test file begins
with what it checks), [`tools/`](../tools/README.md) (generators and checks), [`examples/`](../examples/README.md).
