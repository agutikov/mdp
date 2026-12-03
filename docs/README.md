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
| 9 | [metrics/README.md](metrics/README.md) | user of the library or of `mdp_peer` | the metric catalogue: every metric's definition, unit, source, cost and invariant check, one page per category (index *generated* by `tools/gen_metrics_index.py`) |
| 10 | [metrics/13-verdicts.md](metrics/13-verdicts.md) | user of `mdp_peer` | the seven run verdicts: what each checks, when a run is eligible for goodput claims; fields in [metrics/verdict-fields.md](metrics/verdict-fields.md) and [verdict-schema.json](verdict-schema.json) (*generated* by `tools/gen_verdict_docs.py`) |

The sources are the reference for the implementation: `include/mdp/` (documented
headers), `src/mdp/` (library), `src/peer/` (`mdp_peer`), `tests/` (each test file begins
with what it checks), `examples/`.
