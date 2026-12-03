# Verdict fields

Generated from `src/peer/verdicts.h` by `tools/gen_verdict_docs.py`; do not edit.

Schema version 1. `mdp_peer --verdicts PATH` writes one JSON object: `verdict_schema`, `eligible`,
`failed`, `unavailable`, `verdicts` (one object with a `status` and a `detail` per verdict) and `evidence`, the
numbers the verdicts are a function of, with the `series` of samples. `mdp_peer --evaluate PATH` reads the
evidence of such a document and prints the verdicts again; `tools/verify_run.py` does that after a run and
demands the same answer. The machine-readable form is [verdict-schema.json](../verdict-schema.json); the
definitions are on [13-verdicts.md](13-verdicts.md).

A status is one of `pass`, `fail`, `unavailable` (could not be judged: nothing is claimed) or `not_applicable`
(the peer has no such role).

## Verdicts

| Verdict | Meaning |
| --- | --- |
| `integrity` | Every message the application received is what a peer sent: magic, size, payload checksum and fill pattern. Fails on any message that failed verification. |
| `unique_delivery` | Every message of every source was delivered once and none is missing: no duplicate, no gap in the per-source sequence up to the announced end. Fails on a duplicate or a missing sequence number. |
| `loss_accounting` | Every message is accounted for: messages sent = confirmed + timed out + ended by a restart + outstanding at stop, none outstanding after the drain, none given up with an unknown outcome, and the application's counts equal the library's. Fails on any broken identity. |
| `bounded_memory` | Resident memory and the library's queue gauges stay within their configured limits plus a stated slack, and the memory not explained by the gauges does not grow over the last third of the run (a fit against progress, never against time). |
| `eventual_completion` | The drain reached the end: nothing pending, every expected source announced its end and everything announced arrived, the library's gauges are zero and the library stopped quiet. |
| `no_library_failure` | The library did not stop with an error, no send failed, and it reported no misuse of its own windows (nothing it says can be trusted after that). |
| `clock_sane` | The clocks did not step or run backwards during the run: the monotonic clock never decreases and the real-time clock follows it within the stated step limit between consecutive samples. |

## Evidence

| Field | Type | Meaning |
| --- | --- | --- |
| `role` | string | sender, receiver or both, as in the summary |
| `verify` | boolean | Payload verification was on |
| `receives_load` | boolean | The peer receives load messages (role receiver or both): integrity and unique_delivery apply |
| `completion_defined` | boolean | The run has an end to reach: the peer sends, or waits for expected sources |
| `expect_sources` | integer | Sources expected to announce their end (--expect-sources, 0: none) |
| `expected_sources_met` | boolean | Every expected source announced its end and everything it announced arrived |
| `rx_messages` | integer | Messages the application received from the library, all kinds |
| `rx_verified` | integer | Good load messages received, once each |
| `rx_mismatches` | integer | Messages that failed verification |
| `rx_duplicates` | integer | Good messages received more than once |
| `rx_control` | integer | End-of-stream markers received, first copies |
| `rx_missing` | integer | Sequence numbers missing from the streams received (up to the announced end, else up to the highest seen) |
| `app_sent` | integer | Messages of every kind the application handed to send() and the library accepted |
| `app_confirmed` | integer | Of them, messages the peer confirmed as received |
| `app_timed_out` | integer | Of them, messages the library gave up: outcome unknown |
| `app_restarted` | integer | Of them, messages ended because the peer started a new run: outcome unknown |
| `app_refused` | integer | Of them, messages a closing peer refused: known not delivered |
| `outstanding_at_stop` | integer | Of them, messages with no outcome when the run stopped |
| `requests_sent` | integer | reqresp: requests sent |
| `responses_received` | integer | reqresp: good responses received |
| `lib_messages_delivered` | integer | Library counter messages_delivered at the end |
| `lib_confirmed_received` | integer | Library counter messages_confirmed_received at the end |
| `lib_timed_out` | integer | Library counters messages_timed_out and messages_datagram_exceeds_mtu (a path that cannot carry a datagram) at the end: messages given up, outcome unknown |
| `lib_peer_restarted` | integer | Library counter messages_peer_restarted at the end |
| `lib_refused` | integer | Library counter messages_refused_by_peer at the end |
| `lib_window_anomalies` | integer | Library counter window_anomalies at the end |
| `drain_completed` | boolean | Nothing was pending, no response owed and every expected source complete when the drain ended |
| `library_quiet` | boolean | The library reported quiet when stopped with a drain |
| `drain_pending_transmissions` | integer | Gauge pending_transmissions at the end of the drain |
| `drain_incomplete_messages` | integer | Gauge incomplete_messages at the end of the drain |
| `drain_reassembly_bytes` | integer | Gauge reassembly_bytes at the end of the drain |
| `drain_delivery_queue_length` | integer | Gauge delivery_queue_length at the end of the drain |
| `library_failed` | boolean | The library stopped with an error |
| `library_errors` | string | Errors the library or its use reported, semicolon separated |
| `limit_rx_queue` | integer | Configured max_rx_queue |
| `limit_reassembly_bytes` | integer | Reassembly memory in effect (max_reassembly_bytes, or its default) |
| `limit_incomplete_messages` | integer | Configured max_incomplete_messages |
| `limit_enqueued_messages` | integer | Configured max_enqueued_messages (per peer) |
| `rss_slack_bytes` | integer | Slack of the memory checks: growth of the unexplained resident memory over the last third of the run, and the margin over the hard bound, bytes |
| `rss_limit_bytes` | integer | Hard limit of the resident memory, bytes (0: derived from the configured limits, see the bound in the page of the verdicts) |
| `message_bytes_mean` | integer | Mean payload bytes of the load messages sent and received (the unit of the memory the gauges explain) |
| `message_bytes_max` | integer | Largest payload bytes of a message sent or received |
| `clock_step_limit_ns` | integer | Largest difference between the steps of the real-time and the monotonic clock between two samples, nanoseconds (plus 0.1 % of the interval) |
| `rss_available` | boolean | The resident memory was readable (/proc/self/statm); false: rss_bytes of the samples are 0 and mean nothing |

## Samples of the series

| Field | Type | Meaning |
| --- | --- | --- |
| `mono_ns` | integer | Monotonic clock, nanoseconds |
| `real_ns` | integer | Real-time clock, nanoseconds since the epoch, read between two reads of the monotonic clock |
| `progress` | integer | Load messages sent plus load messages received so far |
| `rss_bytes` | integer | Resident memory of the process, bytes |
| `pending_transmissions` | integer | Gauge pending_transmissions (all peers) |
| `delivery_queue_length` | integer | Gauge delivery_queue_length |
| `incomplete_messages` | integer | Gauge incomplete_messages |
| `reassembly_bytes` | integer | Gauge reassembly_bytes |
| `pending_confirmations` | integer | Gauge pending_confirmations (all peers): the entries the library keeps to confirm what it received and to repeat what the application took |
| `peers` | integer | Peers of the instance |
