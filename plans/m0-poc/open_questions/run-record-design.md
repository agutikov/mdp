# Run record: design note (P2-S6)

First commit of the stage; it fixes the layout before the schema is generated. The sources it merges: the peer's
summary (`src/peer/summary.h`), the library statistics (`include/mdp/stats.h`), the collectors' document and the
fingerprint (`tools/collect`), the verdicts (`src/peer/verdicts.h`, `tools/verify_run.py`). Defaults taken: O-057,
O-058. Cited by nothing in the product.

## What a run produces today, and the problem

| File | Written by | Schema |
| --- | --- | --- |
| `<peer>.json` | `mdp_peer --json` | `docs/peer-summary-schema.json` (rejects unknown keys); `stats` inside is not checked |
| `<peer>.csv` | `mdp_peer --csv` | `docs/stats-schema.json` (`x-csv-columns`) |
| `<peer>.verdicts.json` | `mdp_peer --verdicts` | `docs/verdict-schema.json` |
| `<peer>.json` + key `collectors` | `run_collected.py` (a copy of the summary with an extra key) | `tools/collect/fields.py` lists keys only |
| `fingerprint.json` | `fingerprint.py` | none |
| combined verdicts | `verify_run.py` report | none |

Six kinds of file, three schemas, two that nothing validates, and the merged copy of the summary breaks the schema of
the summary. P3's runner needs one thing to store, compare and refuse.

## Layout (default O-057)

A run is a folder:

```
run.json     one record
series.csv   the statistics time series of every peer
```

`run.json`:

| Key | Content |
| --- | --- |
| `run_schema` | layout version (1) |
| `fingerprint` | the fingerprint document, as `fingerprint.py` writes it |
| `peers[]` | per `mdp_peer` process: `name` (unique), `summary` (exactly what `--json` wrote, unchanged), `collectors` (the collectors' document, or `{"available": false, "reason": ...}` when none was attached), `verdicts` (exactly what `--verdicts` wrote) |
| `verdicts` | the run's: `eligible`, `failed`, `unavailable`, and the status of each verdict (the peers' put together, by the rule of `verify_run.py`) |
| `series` | `file` (`series.csv`) and `rows` (data rows) |

`series.csv`: the header is `run_peer` plus the columns of `stats-schema.json`; then the rows of every peer's `--csv`
in the order of `peers`, each behind its peer's `name`. `series.rows` equals the data rows, so a truncated or swapped
file fails validation.

Choices and why:

* **The collectors' document is a sibling of the summary** (decides O-047), not a key inside it: the summary stays the
  document its own schema describes, and the peer's tests keep validating the unchanged file. The summary keeps its
  `stats`, now validated strictly against the statistics schema inside the record.
* **The verdicts are a sibling of the summary** (decides O-050): the peer keeps writing its own file (the exit status
  and `--evaluate` need it), the record carries a copy, and the run's `verdicts` is the combination.
* **The fingerprint is a top-level key**: one per run, because the peers of a run share the host (a run across hosts
  is P3's decision; the record then has a fingerprint per host, a layout change with a version).
* **The collectors' `label`** (what the numbers are worth on this host) is the fingerprint's: it was a host property
  copied into every peer.
* **A figure is a number or an unavailable figure** everywhere in the collectors and the fingerprint
  (`{"available": false, "reason": ...}`): the schema accepts a zero only as a number, so a missing source can not
  pass for a zero (`tools/collect/common.py`). A key that exists only sometimes (`cpu_share` of a process that used no
  time, `rss_bytes` of a process whose memory lines vanished) is listed as optional in the layout; every other key is
  required: a missing key fails, an unknown key fails.

## One source for the schema

`tools/gen_run_schema.py` builds `docs/run-schema.json` and `docs/run-record.md` from the sources of the parts:

* the summary's fields, from `summary.h` through `gen_peer_schema.py`; the macro rows now carry the unit and a scope
  (`one_host` for the one-way times, whose value is a difference of the clocks of two processes);
* the statistics schema, through `gen_stats_schema.py`, also the columns of `series.csv`;
* the verdict document, through `gen_verdict_docs.py`;
* the collectors and the fingerprint, from the layouts in `tools/collect/fields.py`, next to the unit and meaning of
  every key (a key without both fails the generator, and so does an unused one);
* the definition links, from the `Names` lines of the pages of `docs/metrics/` (`tools/metric_pages.py`): the field
  links to the metrics made from it (default O-058).

`tools/validate_run.py` validates against that file with the standard library only.

## Worked example

A real run (`tools/collect/run_collected.py build/src/peer/mdp_peer`, 2000 requests of 4 KiB, sender and responder on
loopback; host on mains power in the `balanced` profile, so the figures are orientation only), abridged:

```json
{
 "run_schema": 1,
 "fingerprint": {"fingerprint_version": 1, "kernel": {"release": "7.3.4-3-MANJARO", "...": "..."},
   "cpu": {"available": true, "governor": {"powersave": 32}, "...": "..."},
   "power": {"available": true, "ac_online": true, "platform_profile": "balanced"},
   "git": {"available": true, "commit": "<40 hex>", "dirty": true},
   "label": "orientation only: profile=balanced, ac=True, governor=powersave", "...": "..."},
 "peers": [
  {"name": "sender",
   "summary": {"schema": 3, "role": "both", "pattern": "reqresp", "tx_messages": 2000, "tx_payload_bytes": 8192000,
     "tx_confirmed": 2000, "requests_sent": 2000, "responses_received": 2000, "rx_verified": 2000,
     "rx_verified_bytes": 8192000, "rtt_count": 2000, "rtt_us_p50": 1441.791, "rtt_us_p99": 2883.583,
     "oneway_count": 0, "msgs_per_s": 10083.06, "cpu_ns_per_msg": 37924.25, "primary_label": "goodput",
     "exit_status": 0, "...": "sources, stats"},
   "collectors": {"collectors_version": 1,
     "process": {"available": true, "cpu_s": 0.15, "rss_peak_bytes": 8134656, "...": "threads, series"},
     "perf": {"available": true, "scope": "user", "cycles": {"available": true, "value": 204174270, "running_percent": 31.0}, "...": "..."},
     "allocations": {"available": false, "reason": "not a -Dcount_allocs=true build run with the counter preloaded"},
     "derived": {"available": true, "messages": 4000, "cycles_per_message": 51043.5675, "...": "..."}, "...": "sockets, kernel, stability"},
   "verdicts": {"verdict_schema": 1, "eligible": true, "failed": [], "unavailable": [],
     "verdicts": {"integrity": {"status": "pass", "detail": "..."}, "...": "seven verdicts"}, "evidence": "..."}},
  {"name": "receiver", "...": "the same keys"}],
 "verdicts": {"eligible": true, "failed": [], "unavailable": [],
   "verdicts": {"integrity": "pass", "unique_delivery": "pass", "loss_accounting": "pass", "bounded_memory": "pass",
                "eventual_completion": "pass", "no_library_failure": "pass", "clock_sane": "pass"}},
 "series": {"file": "series.csv", "rows": 39}
}
```

The figures agree with each other, which is what `validate_run.py` and the metric checks hold:

* payload bytes: $2000 \times 4096 = 8\,192\,000$ = `tx_payload_bytes` = `rx_verified_bytes`;
* cycles per message: the pair's cycles over the messages sent plus received, $204\,174\,270 / (2000 + 2000) = 51\,043.5675$;
* CPU per message and its inverse: $10^9 / 37\,924.25 = 26\,368.35$ messages per CPU second (`derived.messages_per_cpu_s`);
* `series.rows` $= 39$: the rows of the two peers' own CSV files, `wc -l` of `series.csv` minus the header;
* `oneway_count` is 0 at the requester and its `oneway_*` fields are marked *valid on one host only* in the field
  table: the receiver's count (2000) is the one that means something, and only because both ran on one host.

## Tests

* `run_schema` (gate): the generator `--check`; the validator against every scenario of `tests/peer/run_peer_tests.py`
  (each scenario's peers are put into a record and validated, the six of the scenario table among them); a negative
  case per kind of error (unknown key, missing key, wrong type, a zero in place of an unavailable figure, a series with
  a foreign peer or a wrong row count, verdicts that are not the peers' put together).
* The committed example `tools/collect/example/run.json` validates and stays in step with the registry.
* C++: the summary written by `summary_to_json` is read back by Glaze into the same fields and written again
  byte for byte (`test_peer_units`); the verdict document already has its round trip (`test_verdicts`).
