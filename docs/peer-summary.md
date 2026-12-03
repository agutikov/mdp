# mdp_peer summary fields

Generated from `src/peer/summary.h` by `tools/gen_peer_schema.py`; do not edit.

Schema version 3. `mdp_peer --json PATH` writes one JSON object with these fields, a
`sources` array (one entry per stream received) and `stats` (the library statistics, see
[statistics.md](statistics.md)); `--summary-csv PATH` writes a header and one row of the flat fields in
this order. The machine-readable form is [peer-summary-schema.json](peer-summary-schema.json).

| Field | Type | Meaning |
| --- | --- | --- |
| `schema` | integer | Summary schema version |
| `tool` | string | Always mdp_peer |
| `profile` | string | Run profile: iops or bulk |
| `pattern` | string | Traffic pattern: uni, bi or reqresp |
| `role` | string | sender (destinations, pattern uni), receiver (no destinations) or both (destinations with pattern bi or reqresp) |
| `source_id` | integer | Source number carried in the payloads this peer sends (--id) |
| `listen` | string | Bound local endpoint, ip:port |
| `destinations` | string | Destinations, comma separated, with weights |
| `size_spec` | string | Message size specification as given or defaulted by the profile |
| `rate_spec` | string | Rate specification as given (max: not paced) |
| `mode` | string | open_loop (deadline schedule), closed_loop (bounded outstanding) or receive_only |
| `outstanding` | integer | Messages in flight at most (0: unbounded) |
| `verify` | boolean | Payloads were checked on receipt |
| `seed` | integer | Seed of the message sizes and of the fault filter |
| `checksum` | string | Library datagram checksum: crc32c or off |
| `library_config` | string | Library configuration in force, key=value pairs separated by semicolons |
| `requested_duration_s` | number | Requested generation duration in seconds (0: none) |
| `requested_count` | integer | Requested number of messages (0: none) |
| `warmup_s` | number | Warm-up left out of the rates, seconds |
| `generation_s` | number | Time messages were generated (receivers: time until the run ended), seconds |
| `drain_s` | number | Time from the end of generation to the end of the drain, seconds |
| `run_s` | number | Total run time, seconds |
| `window_s` | number | Length of the window the rates are computed over, seconds |
| `window_basis` | string | How the window ends: duration (end of generation), count (last completion) or receive (last verified message) |
| `tx_messages` | integer | Load messages (data or request) accepted by send() |
| `tx_payload_bytes` | integer | Payload bytes of those messages |
| `tx_confirmed` | integer | Load messages the peer confirmed as received (received_by_peer) |
| `tx_delivered_confirmed` | integer | Load messages the peer confirmed as delivered to its application |
| `tx_timed_out` | integer | Messages given up by the library: outcome unknown |
| `tx_delivery_timed_out` | integer | Messages received by the peer whose delivered confirmation did not arrive in time |
| `tx_peer_restarted` | integer | Messages ended because the peer started a new run before confirming them: outcome unknown |
| `tx_refused` | integer | Messages a closing peer refused: known not delivered |
| `send_queue_full_retries` | integer | send() calls refused with queue_full and tried again |
| `late_sends` | integer | Open loop: messages sent more than 1 ms after their intended time |
| `schedule_lag_max_us` | number | Open loop: largest delay of a message behind its intended send time, microseconds |
| `requests_sent` | integer | reqresp: requests sent |
| `responses_received` | integer | reqresp: good responses received |
| `requests_timed_out` | integer | reqresp: requests the library gave up |
| `late_responses` | integer | reqresp: responses for a request that was not open (given up or answered) |
| `responses_sent` | integer | reqresp: responses sent by this peer as a responder |
| `eos_sent` | integer | End-of-stream markers sent |
| `rx_messages` | integer | Messages received from the library, all kinds |
| `rx_verified` | integer | Good load messages received (data, request or response), once each |
| `rx_verified_bytes` | integer | Payload bytes of those messages |
| `rx_mismatches` | integer | Messages that failed verification |
| `rx_mismatch_checksum` | integer | Mismatches: wrong size, checksum or fill |
| `rx_mismatch_other` | integer | Mismatches: wrong magic, kind, source of a peer, sequence 0 or beyond the announced end |
| `rx_duplicates` | integer | Good messages received more than once |
| `rx_missing` | integer | Sequence numbers missing from the streams received (up to the announced end, else up to the highest seen) |
| `rx_sources` | integer | Sources seen |
| `rx_sources_ended` | integer | Sources that announced their end of stream |
| `delivered_digest` | string | Order-independent digest of the good messages received, hexadecimal: equal runs deliver equal sets |
| `verification_clean` | boolean | Verification on, and none of the verdicts integrity, unique_delivery and loss_accounting failed (no mismatch, duplicate, missing message, unknown outcome or broken count) |
| `msgs_per_s` | number | Messages per second over the window |
| `payload_gbytes_per_s` | number | Payload gigabytes (10^9 bytes) per second over the window |
| `payload_gbit_per_s` | number | Payload gigabits per second over the window |
| `tx_packets_per_s` | number | Library datagrams sent per second over the window |
| `rx_packets_per_s` | number | Library datagrams received per second over the window |
| `rate_source` | string | What the rates count: rx_verified (messages received and checked) or tx_confirmed (messages the peer confirmed) |
| `primary_metric` | string | The primary metric of the profile: messages_per_s (iops) or payload_gbytes_per_s (bulk) |
| `primary_value` | number | Its value |
| `primary_unit` | string | Its unit: msg/s or GB/s |
| `primary_label` | string | goodput when verified, drained and clean, no verdict failed, the run eligible for goodput claims and counted at the receiver; otherwise wire rate |
| `cpu_user_s` | number | Process user CPU time over the run (getrusage), seconds |
| `cpu_system_s` | number | Process system CPU time over the run (getrusage), seconds |
| `cpu_ns_per_msg` | number | Process CPU nanoseconds per message sent plus message received, over the window |
| `cpu_ns_per_byte` | number | Process CPU nanoseconds per payload byte sent plus received, over the window |
| `cpu_threads_known` | boolean | Per-thread CPU times were available (/proc) |
| `cpu_recv_thread_s` | number | CPU time of the library receiver thread, seconds (clock tick resolution) |
| `cpu_send_thread_s` | number | CPU time of the library sender thread, seconds |
| `cpu_app_threads_s` | number | CPU time of the peer's own threads, seconds |
| `confirm_count` | integer | Time from send() to the received confirmation, samples |
| `confirm_us_mean` | number | Time from send() to the received confirmation, mean, microseconds |
| `confirm_us_p50` | number | Time from send() to the received confirmation, median, microseconds |
| `confirm_us_p90` | number | Time from send() to the received confirmation, 90th percentile, microseconds |
| `confirm_us_p95` | number | Time from send() to the received confirmation, 95th percentile, microseconds |
| `confirm_us_p99` | number | Time from send() to the received confirmation, 99th percentile, microseconds |
| `confirm_us_p999` | number | Time from send() to the received confirmation, 99.9th percentile, microseconds |
| `confirm_us_max` | number | Time from send() to the received confirmation, maximum, microseconds |
| `confirm_intended_count` | integer | Open loop: time from the intended send time to the received confirmation (no samples in a closed loop), samples |
| `confirm_intended_us_mean` | number | Open loop: time from the intended send time to the received confirmation (no samples in a closed loop), mean, microseconds |
| `confirm_intended_us_p50` | number | Open loop: time from the intended send time to the received confirmation (no samples in a closed loop), median, microseconds |
| `confirm_intended_us_p90` | number | Open loop: time from the intended send time to the received confirmation (no samples in a closed loop), 90th percentile, microseconds |
| `confirm_intended_us_p95` | number | Open loop: time from the intended send time to the received confirmation (no samples in a closed loop), 95th percentile, microseconds |
| `confirm_intended_us_p99` | number | Open loop: time from the intended send time to the received confirmation (no samples in a closed loop), 99th percentile, microseconds |
| `confirm_intended_us_p999` | number | Open loop: time from the intended send time to the received confirmation (no samples in a closed loop), 99.9th percentile, microseconds |
| `confirm_intended_us_max` | number | Open loop: time from the intended send time to the received confirmation (no samples in a closed loop), maximum, microseconds |
| `oneway_count` | integer | Time from building a message to its receipt (same host clock only), samples |
| `oneway_us_mean` | number | Time from building a message to its receipt (same host clock only), mean, microseconds |
| `oneway_us_p50` | number | Time from building a message to its receipt (same host clock only), median, microseconds |
| `oneway_us_p90` | number | Time from building a message to its receipt (same host clock only), 90th percentile, microseconds |
| `oneway_us_p95` | number | Time from building a message to its receipt (same host clock only), 95th percentile, microseconds |
| `oneway_us_p99` | number | Time from building a message to its receipt (same host clock only), 99th percentile, microseconds |
| `oneway_us_p999` | number | Time from building a message to its receipt (same host clock only), 99.9th percentile, microseconds |
| `oneway_us_max` | number | Time from building a message to its receipt (same host clock only), maximum, microseconds |
| `rtt_count` | integer | reqresp: round trip time of a request, samples |
| `rtt_us_mean` | number | reqresp: round trip time of a request, mean, microseconds |
| `rtt_us_p50` | number | reqresp: round trip time of a request, median, microseconds |
| `rtt_us_p90` | number | reqresp: round trip time of a request, 90th percentile, microseconds |
| `rtt_us_p95` | number | reqresp: round trip time of a request, 95th percentile, microseconds |
| `rtt_us_p99` | number | reqresp: round trip time of a request, 99th percentile, microseconds |
| `rtt_us_p999` | number | reqresp: round trip time of a request, 99.9th percentile, microseconds |
| `rtt_us_max` | number | reqresp: round trip time of a request, maximum, microseconds |
| `rtt_intended_count` | integer | reqresp, open loop: time from the intended send time of a request to its response (no samples in a closed loop), samples |
| `rtt_intended_us_mean` | number | reqresp, open loop: time from the intended send time of a request to its response (no samples in a closed loop), mean, microseconds |
| `rtt_intended_us_p50` | number | reqresp, open loop: time from the intended send time of a request to its response (no samples in a closed loop), median, microseconds |
| `rtt_intended_us_p90` | number | reqresp, open loop: time from the intended send time of a request to its response (no samples in a closed loop), 90th percentile, microseconds |
| `rtt_intended_us_p95` | number | reqresp, open loop: time from the intended send time of a request to its response (no samples in a closed loop), 95th percentile, microseconds |
| `rtt_intended_us_p99` | number | reqresp, open loop: time from the intended send time of a request to its response (no samples in a closed loop), 99th percentile, microseconds |
| `rtt_intended_us_p999` | number | reqresp, open loop: time from the intended send time of a request to its response (no samples in a closed loop), 99.9th percentile, microseconds |
| `rtt_intended_us_max` | number | reqresp, open loop: time from the intended send time of a request to its response (no samples in a closed loop), maximum, microseconds |
| `retransmitted_bytes_share` | number | Share of the datagram bytes the library decided to send that were retransmissions of data (counted before this peer's fault filter: a dropped retransmission counts, a duplicate does not) |
| `request_recovery_known` | boolean | reqresp with a scripted fault (--script, --outage): the filter dropped a datagram and a request took a retransmission timeout or more, so request_recovery_ms is a measurement (false: not measured, the value is 0) |
| `request_recovery_ms` | number | Milliseconds from the last datagram the fault filter dropped to the completion of the latest request that took a retransmission timeout or more (never negative when known) |
| `reassembly_bytes_peak` | integer | Highest reassembly memory seen in a statistics sample, bytes |
| `drain_completed` | boolean | Nothing was pending when the drain ended and the library was quiet |
| `exit_status` | integer | Process exit status: 0 unless a verdict failed (the verdicts of the run, written by --verdicts) |
| `failure` | string | The details of the failed verdicts (semicolon separated), empty when the exit status is 0 |
