# Documentation

Read in this order. Pages marked *generated* are produced from the source by a
generator that the test script checks; edit the generator, not the page.

| # | Page | For | Content |
| --- | --- | --- | --- |
| 1 | [protocol.md](protocol.md) | what and why | wire format, packet kinds, reliability, validation, large messages |
| 2 | [api.md](api.md) | user of the library | contexts, peers, send and receive, events, threads, behaviour of the data path |
| 3 | [config-keys.md](config-keys.md) | user of the library | every configuration key, default and state (*generated* by `tools/gen_config_docs.py`) |
| 4 | [statistics.md](statistics.md) | user of the library | counters, gauges, logging, JSON and CSV output |
| 5 | [stats-schema.json](stats-schema.json) | tools | schema of the statistics output (*generated* by `tools/gen_stats_schema.py`) |
| 6 | [peer.md](peer.md) | user of `mdp_peer` | roles, load, verification, draining, exit status, what the numbers mean |
| 7 | [peer-summary.md](peer-summary.md) | user of `mdp_peer` | fields of the summary (*generated* by `tools/gen_peer_schema.py`) |
| 8 | [peer-summary-schema.json](peer-summary-schema.json) | tools | schema of the summary (*generated*) |
| 9 | [run-record.md](run-record.md) | user of `mdp_peer` | the record of a run, `run.json` and `series.csv`: every field with its unit, the metric that defines it and whether it is valid on one host only (*generated* by `tools/gen_run_schema.py`) |
| 10 | [run-schema.json](run-schema.json) | tools | schema of the run record (*generated*); `tools/validate_run.py` checks a run against it |
| 11 | [metrics/README.md](metrics/README.md) | user of the library or of `mdp_peer` | the metric catalogue: every metric's definition, unit, source, cost and invariant check, one page per category (index *generated* by `tools/gen_metrics_index.py`) |
| 12 | [metrics/13-verdicts.md](metrics/13-verdicts.md) | user of `mdp_peer` | the seven run verdicts: what each checks, when a run is eligible for goodput claims; fields in [metrics/verdict-fields.md](metrics/verdict-fields.md) and [verdict-schema.json](verdict-schema.json) (*generated* by `tools/gen_verdict_docs.py`) |
| 13 | [architecture/README.md](architecture/README.md) | implementation | how a context is built: [threads and locks](architecture/threads.md), [the way of a datagram](architecture/datapath.md), [per-peer and per-context state](architecture/state.md), [a message and its confirmations](architecture/sequence.md), as pictures (`dot` sources with stamped renderings) with the source files and functions each one rests on; [the inventory](architecture/inventory.md) of every thread, queue, map, mutex and condition variable of `src/mdp/` (*generated* by `tools/gen_diagrams.py`, which also renders the pictures and checks the pages) |

The sources are the reference for the implementation: `include/mdp/` (documented
headers), `src/mdp/` (library), `src/peer/` (`mdp_peer`), `tests/` (each test file begins
with what it checks), `examples/`.
