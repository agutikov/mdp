# mdp_peer summary fields

Generated from `src/peer/summary.h` by `tools/gen_peer_schema.py`; do not edit.

Schema version 3. `mdp_peer --json PATH` writes one JSON object with these fields, a
`sources` array (one entry per stream received) and `stats` (the library statistics, see
[statistics.md](statistics.md)); `--summary-csv PATH` writes a header and one row of the flat fields in
this order. The machine-readable form is [peer-summary-schema.json](peer-summary-schema.json).

Each field has a unit and, where a metric of the catalogue is made from it, the metrics that define it
(links into [metrics/](metrics/README.md)). A field marked *one host only* is a difference of the readings of
the clocks of two processes: it means something only when both ran on one host.

| Field | Type | Unit | Definition | Meaning |
| --- | --- | --- | --- | --- |
| `schema` | integer | version |  | Summary schema version |
| `tool` | string | text |  | The program that wrote the summary: mdp_peer, or a baseline (udp_mmsg, tcp_framed, iperf2) |
| `profile` | string | text |  | Run profile: iops or bulk |
| `pattern` | string | text |  | Traffic pattern: uni, bi or reqresp |
| `role` | string | text |  | sender (destinations, pattern uni), receiver (no destinations) or both (destinations with pattern bi or reqresp) |
| `source_id` | integer | number |  | Source number carried in the payloads this peer sends (--id) |
| `listen` | string | text |  | Bound local endpoint, ip:port |
| `destinations` | string | text |  | Destinations, comma separated, with weights |
| `size_spec` | string | text |  | Message size specification as given or defaulted by the profile |
| `rate_spec` | string | text |  | Rate specification as given (max: not paced) |
| `mode` | string | text | [`schedule_lag`](metrics/03-latency.md#schedule_lag) | open_loop (deadline schedule), closed_loop (bounded outstanding) or receive_only |
| `outstanding` | integer | messages |  | Messages in flight at most (0: unbounded) |
| `verify` | boolean | flag | [`integrity`](metrics/13-verdicts.md#integrity), [`unique_delivery`](metrics/13-verdicts.md#unique_delivery) | Payloads were checked on receipt |
| `seed` | integer | number |  | Seed of the message sizes and of the fault filter |
| `checksum` | string | text |  | Library datagram checksum: crc32c or off |
| `library_config` | string | text |  | Library configuration in force, key=value pairs separated by semicolons |
| `requested_duration_s` | number | seconds |  | Requested generation duration in seconds (0: none) |
| `requested_count` | integer | messages |  | Requested number of messages (0: none) |
| `warmup_s` | number | seconds |  | Warm-up left out of the rates, seconds |
| `generation_s` | number | seconds |  | Time messages were generated (receivers: time until the run ended), seconds |
| `drain_s` | number | seconds |  | Time from the end of generation to the end of the drain, seconds |
| `run_s` | number | seconds | [`cpu_utilization_process`](metrics/08-resources.md#cpu_utilization_process), [`cpu_utilization_thread`](metrics/08-resources.md#cpu_utilization_thread) | Total run time, seconds |
| `window_s` | number | seconds | [`messages_per_s`](metrics/01-throughput.md#messages_per_s), [`payload_bytes_per_s`](metrics/01-throughput.md#payload_bytes_per_s) | Length of the window the rates are computed over, seconds |
| `window_basis` | string | text |  | How the window ends: duration (end of generation), count (last completion) or receive (last verified message) |
| `tx_messages` | integer | messages | [`messages_given_up`](metrics/05-reliability.md#messages_given_up) | Load messages (data or request) accepted by send() |
| `tx_payload_bytes` | integer | bytes | [`goodput_payload_bytes_per_s`](metrics/02-goodput.md#goodput_payload_bytes_per_s) | Payload bytes of those messages |
| `tx_confirmed` | integer | messages | [`messages_per_s`](metrics/01-throughput.md#messages_per_s), [`messages_confirmed_received`](metrics/02-goodput.md#messages_confirmed_received), [`confirmation_time`](metrics/03-latency.md#confirmation_time), [`messages_given_up`](metrics/05-reliability.md#messages_given_up) | Load messages the peer confirmed as received (received_by_peer) |
| `tx_delivered_confirmed` | integer | messages |  | Load messages the peer confirmed as delivered to its application |
| `tx_timed_out` | integer | messages | [`messages_given_up`](metrics/05-reliability.md#messages_given_up) | Messages given up by the library: outcome unknown |
| `tx_delivery_timed_out` | integer | messages |  | Messages received by the peer whose delivered confirmation did not arrive in time |
| `tx_peer_restarted` | integer | messages | [`messages_given_up`](metrics/05-reliability.md#messages_given_up) | Messages ended because the peer started a new run before confirming them: outcome unknown |
| `tx_refused` | integer | messages |  | Messages a closing peer refused: known not delivered |
| `send_queue_full_retries` | integer | calls |  | send() calls refused with queue_full and tried again |
| `late_sends` | integer | messages | [`schedule_lag`](metrics/03-latency.md#schedule_lag) | Open loop: messages sent more than 1 ms after their intended time |
| `schedule_lag_max_us` | number | microseconds | [`schedule_lag`](metrics/03-latency.md#schedule_lag) | Open loop: largest delay of a message behind its intended send time, microseconds |
| `requests_sent` | integer | requests | [`requests_per_s`](metrics/02-goodput.md#requests_per_s), [`loss_accounting`](metrics/13-verdicts.md#loss_accounting) | reqresp: requests sent |
| `responses_received` | integer | responses | [`requests_per_s`](metrics/02-goodput.md#requests_per_s), [`rtt`](metrics/03-latency.md#rtt), [`cpu_per_request`](metrics/09-cpu-efficiency.md#cpu_per_request), [`loss_accounting`](metrics/13-verdicts.md#loss_accounting) | reqresp: good responses received |
| `requests_timed_out` | integer | requests | [`requests_per_s`](metrics/02-goodput.md#requests_per_s) | reqresp: requests the library gave up |
| `late_responses` | integer | responses | [`requests_per_s`](metrics/02-goodput.md#requests_per_s) | reqresp: responses for a request that was not open (given up or answered) |
| `responses_sent` | integer | responses |  | reqresp: responses sent by this peer as a responder |
| `eos_sent` | integer | markers |  | End-of-stream markers sent |
| `rx_messages` | integer | messages | [`loss_accounting`](metrics/13-verdicts.md#loss_accounting) | Messages received from the library, all kinds |
| `rx_verified` | integer | messages | [`messages_per_s`](metrics/01-throughput.md#messages_per_s), [`goodput_messages_per_s`](metrics/02-goodput.md#goodput_messages_per_s), [`per_peer_fairness`](metrics/11-stability.md#per_peer_fairness), [`integrity`](metrics/13-verdicts.md#integrity), [`unique_delivery`](metrics/13-verdicts.md#unique_delivery), [`loss_accounting`](metrics/13-verdicts.md#loss_accounting) | Good load messages received (data, request or response), once each |
| `rx_verified_bytes` | integer | bytes | [`goodput_payload_bytes_per_s`](metrics/02-goodput.md#goodput_payload_bytes_per_s) | Payload bytes of those messages |
| `rx_mismatches` | integer | messages | [`messages_duplicated_to_application`](metrics/05-reliability.md#messages_duplicated_to_application), [`integrity`](metrics/13-verdicts.md#integrity), [`loss_accounting`](metrics/13-verdicts.md#loss_accounting) | Messages that failed verification |
| `rx_mismatch_checksum` | integer | messages |  | Mismatches: wrong size, checksum or fill |
| `rx_mismatch_other` | integer | messages |  | Mismatches: wrong magic, kind, source of a peer, sequence 0 or beyond the announced end |
| `rx_duplicates` | integer | messages | [`messages_duplicated_to_application`](metrics/05-reliability.md#messages_duplicated_to_application), [`unique_delivery`](metrics/13-verdicts.md#unique_delivery), [`loss_accounting`](metrics/13-verdicts.md#loss_accounting) | Good messages received more than once |
| `rx_missing` | integer | messages | [`messages_missing`](metrics/05-reliability.md#messages_missing), [`unique_delivery`](metrics/13-verdicts.md#unique_delivery) | Sequence numbers missing from the streams received (up to the announced end, else up to the highest seen) |
| `rx_sources` | integer | sources | [`messages_missing`](metrics/05-reliability.md#messages_missing), [`per_peer_fairness`](metrics/11-stability.md#per_peer_fairness) | Sources seen |
| `rx_sources_ended` | integer | sources | [`messages_missing`](metrics/05-reliability.md#messages_missing) | Sources that announced their end of stream |
| `delivered_digest` | string | text | [`messages_duplicated_to_application`](metrics/05-reliability.md#messages_duplicated_to_application) | Order-independent digest of the good messages received, hexadecimal: equal runs deliver equal sets |
| `verification_clean` | boolean | flag | [`goodput_messages_per_s`](metrics/02-goodput.md#goodput_messages_per_s) | Verification on, and none of the verdicts integrity, unique_delivery and loss_accounting failed (no mismatch, duplicate, missing message, unknown outcome or broken count) |
| `msgs_per_s` | number | messages per second | [`messages_per_s`](metrics/01-throughput.md#messages_per_s), [`goodput_messages_per_s`](metrics/02-goodput.md#goodput_messages_per_s), [`requests_per_s`](metrics/02-goodput.md#requests_per_s) | Messages per second over the window |
| `payload_gbytes_per_s` | number | gigabytes per second | [`payload_bytes_per_s`](metrics/01-throughput.md#payload_bytes_per_s), [`goodput_payload_bytes_per_s`](metrics/02-goodput.md#goodput_payload_bytes_per_s) | Payload gigabytes (10^9 bytes) per second over the window |
| `payload_gbit_per_s` | number | gigabits per second | [`payload_bytes_per_s`](metrics/01-throughput.md#payload_bytes_per_s) | Payload gigabits per second over the window |
| `tx_packets_per_s` | number | datagrams per second | [`tx_packets_per_s`](metrics/01-throughput.md#tx_packets_per_s) | Library datagrams sent per second over the window |
| `rx_packets_per_s` | number | datagrams per second | [`rx_packets_per_s`](metrics/01-throughput.md#rx_packets_per_s) | Library datagrams received per second over the window |
| `rate_source` | string | text | [`messages_per_s`](metrics/01-throughput.md#messages_per_s), [`goodput_messages_per_s`](metrics/02-goodput.md#goodput_messages_per_s) | What the rates count: rx_verified (messages received and checked), tx_confirmed (messages the peer confirmed), tx_sent (a baseline sender: messages handed to the transport, nothing confirmed them one by one) or wire_report (a baseline that reports bytes it did not verify) |
| `primary_metric` | string | text |  | The primary metric of the profile: messages_per_s (iops) or payload_gbytes_per_s (bulk) |
| `primary_value` | number | number |  | Its value |
| `primary_unit` | string | text |  | Its unit: msg/s or GB/s |
| `primary_label` | string | text | [`goodput_messages_per_s`](metrics/02-goodput.md#goodput_messages_per_s), [`goodput_payload_bytes_per_s`](metrics/02-goodput.md#goodput_payload_bytes_per_s) | goodput when verified, drained and clean, no verdict failed, the run eligible for goodput claims and counted at the receiver; otherwise wire rate |
| `cpu_user_s` | number | seconds | [`cpu_utilization_process`](metrics/08-resources.md#cpu_utilization_process) | Process user CPU time over the run (getrusage), seconds |
| `cpu_system_s` | number | seconds | [`cpu_utilization_process`](metrics/08-resources.md#cpu_utilization_process) | Process system CPU time over the run (getrusage), seconds |
| `cpu_ns_per_msg` | number | nanoseconds per message | [`cpu_ns_per_message`](metrics/09-cpu-efficiency.md#cpu_ns_per_message), [`cpu_ns_per_payload_byte`](metrics/09-cpu-efficiency.md#cpu_ns_per_payload_byte), [`cpu_per_request`](metrics/09-cpu-efficiency.md#cpu_per_request), [`messages_per_s_per_core`](metrics/09-cpu-efficiency.md#messages_per_s_per_core) | Process CPU nanoseconds per message sent plus message received, over the window |
| `cpu_ns_per_byte` | number | nanoseconds per byte | [`cpu_ns_per_payload_byte`](metrics/09-cpu-efficiency.md#cpu_ns_per_payload_byte) | Process CPU nanoseconds per payload byte sent plus received, over the window |
| `cpu_threads_known` | boolean | flag | [`cpu_utilization_thread`](metrics/08-resources.md#cpu_utilization_thread) | Per-thread CPU times were available (/proc) |
| `cpu_recv_thread_s` | number | seconds | [`cpu_utilization_thread`](metrics/08-resources.md#cpu_utilization_thread) | CPU time of the library receiver thread, seconds (clock tick resolution) |
| `cpu_send_thread_s` | number | seconds | [`cpu_utilization_thread`](metrics/08-resources.md#cpu_utilization_thread) | CPU time of the library sender thread, seconds |
| `cpu_app_threads_s` | number | seconds | [`cpu_utilization_thread`](metrics/08-resources.md#cpu_utilization_thread) | CPU time of the peer's own threads, seconds |
| `confirm_count` | integer | samples | [`confirmation_time`](metrics/03-latency.md#confirmation_time), [`tail_confirmation_time`](metrics/04-tail-latency.md#tail_confirmation_time) | Time from send() to the received confirmation, samples |
| `confirm_us_mean` | number | microseconds | [`confirmation_time`](metrics/03-latency.md#confirmation_time) | Time from send() to the received confirmation, mean, microseconds |
| `confirm_us_p50` | number | microseconds | [`confirmation_time`](metrics/03-latency.md#confirmation_time), [`tail_confirmation_time`](metrics/04-tail-latency.md#tail_confirmation_time) | Time from send() to the received confirmation, median, microseconds |
| `confirm_us_p90` | number | microseconds | [`confirmation_time`](metrics/03-latency.md#confirmation_time), [`tail_confirmation_time`](metrics/04-tail-latency.md#tail_confirmation_time) | Time from send() to the received confirmation, 90th percentile, microseconds |
| `confirm_us_p95` | number | microseconds | [`confirmation_time`](metrics/03-latency.md#confirmation_time), [`tail_confirmation_time`](metrics/04-tail-latency.md#tail_confirmation_time) | Time from send() to the received confirmation, 95th percentile, microseconds |
| `confirm_us_p99` | number | microseconds | [`confirmation_time`](metrics/03-latency.md#confirmation_time), [`tail_confirmation_time`](metrics/04-tail-latency.md#tail_confirmation_time) | Time from send() to the received confirmation, 99th percentile, microseconds |
| `confirm_us_p999` | number | microseconds | [`confirmation_time`](metrics/03-latency.md#confirmation_time), [`tail_confirmation_time`](metrics/04-tail-latency.md#tail_confirmation_time) | Time from send() to the received confirmation, 99.9th percentile, microseconds |
| `confirm_us_max` | number | microseconds | [`confirmation_time`](metrics/03-latency.md#confirmation_time), [`tail_confirmation_time`](metrics/04-tail-latency.md#tail_confirmation_time) | Time from send() to the received confirmation, maximum, microseconds |
| `confirm_intended_count` | integer | samples | [`latency_from_intended_time`](metrics/03-latency.md#latency_from_intended_time) | Open loop: time from the intended send time to the received confirmation (no samples in a closed loop), samples |
| `confirm_intended_us_mean` | number | microseconds | [`latency_from_intended_time`](metrics/03-latency.md#latency_from_intended_time) | Open loop: time from the intended send time to the received confirmation (no samples in a closed loop), mean, microseconds |
| `confirm_intended_us_p50` | number | microseconds | [`latency_from_intended_time`](metrics/03-latency.md#latency_from_intended_time) | Open loop: time from the intended send time to the received confirmation (no samples in a closed loop), median, microseconds |
| `confirm_intended_us_p90` | number | microseconds | [`latency_from_intended_time`](metrics/03-latency.md#latency_from_intended_time) | Open loop: time from the intended send time to the received confirmation (no samples in a closed loop), 90th percentile, microseconds |
| `confirm_intended_us_p95` | number | microseconds | [`latency_from_intended_time`](metrics/03-latency.md#latency_from_intended_time) | Open loop: time from the intended send time to the received confirmation (no samples in a closed loop), 95th percentile, microseconds |
| `confirm_intended_us_p99` | number | microseconds | [`latency_from_intended_time`](metrics/03-latency.md#latency_from_intended_time) | Open loop: time from the intended send time to the received confirmation (no samples in a closed loop), 99th percentile, microseconds |
| `confirm_intended_us_p999` | number | microseconds | [`latency_from_intended_time`](metrics/03-latency.md#latency_from_intended_time) | Open loop: time from the intended send time to the received confirmation (no samples in a closed loop), 99.9th percentile, microseconds |
| `confirm_intended_us_max` | number | microseconds | [`latency_from_intended_time`](metrics/03-latency.md#latency_from_intended_time) | Open loop: time from the intended send time to the received confirmation (no samples in a closed loop), maximum, microseconds |
| `oneway_count` | integer | samples (*one host only*) | [`oneway_time`](metrics/03-latency.md#oneway_time), [`tail_oneway_time`](metrics/04-tail-latency.md#tail_oneway_time) | Time from building a message to its receipt (same host clock only), samples |
| `oneway_us_mean` | number | microseconds (*one host only*) | [`oneway_time`](metrics/03-latency.md#oneway_time) | Time from building a message to its receipt (same host clock only), mean, microseconds |
| `oneway_us_p50` | number | microseconds (*one host only*) | [`oneway_time`](metrics/03-latency.md#oneway_time), [`tail_oneway_time`](metrics/04-tail-latency.md#tail_oneway_time) | Time from building a message to its receipt (same host clock only), median, microseconds |
| `oneway_us_p90` | number | microseconds (*one host only*) | [`oneway_time`](metrics/03-latency.md#oneway_time), [`tail_oneway_time`](metrics/04-tail-latency.md#tail_oneway_time) | Time from building a message to its receipt (same host clock only), 90th percentile, microseconds |
| `oneway_us_p95` | number | microseconds (*one host only*) | [`oneway_time`](metrics/03-latency.md#oneway_time), [`tail_oneway_time`](metrics/04-tail-latency.md#tail_oneway_time) | Time from building a message to its receipt (same host clock only), 95th percentile, microseconds |
| `oneway_us_p99` | number | microseconds (*one host only*) | [`oneway_time`](metrics/03-latency.md#oneway_time), [`tail_oneway_time`](metrics/04-tail-latency.md#tail_oneway_time) | Time from building a message to its receipt (same host clock only), 99th percentile, microseconds |
| `oneway_us_p999` | number | microseconds (*one host only*) | [`oneway_time`](metrics/03-latency.md#oneway_time), [`tail_oneway_time`](metrics/04-tail-latency.md#tail_oneway_time) | Time from building a message to its receipt (same host clock only), 99.9th percentile, microseconds |
| `oneway_us_max` | number | microseconds (*one host only*) | [`oneway_time`](metrics/03-latency.md#oneway_time), [`tail_oneway_time`](metrics/04-tail-latency.md#tail_oneway_time) | Time from building a message to its receipt (same host clock only), maximum, microseconds |
| `rtt_count` | integer | samples | [`rtt`](metrics/03-latency.md#rtt), [`tail_rtt`](metrics/04-tail-latency.md#tail_rtt) | reqresp: round trip time of a request, samples |
| `rtt_us_mean` | number | microseconds | [`rtt`](metrics/03-latency.md#rtt) | reqresp: round trip time of a request, mean, microseconds |
| `rtt_us_p50` | number | microseconds | [`rtt`](metrics/03-latency.md#rtt), [`tail_rtt`](metrics/04-tail-latency.md#tail_rtt), [`request_recovery_time`](metrics/06-recovery.md#request_recovery_time) | reqresp: round trip time of a request, median, microseconds |
| `rtt_us_p90` | number | microseconds | [`rtt`](metrics/03-latency.md#rtt), [`tail_rtt`](metrics/04-tail-latency.md#tail_rtt) | reqresp: round trip time of a request, 90th percentile, microseconds |
| `rtt_us_p95` | number | microseconds | [`rtt`](metrics/03-latency.md#rtt), [`tail_rtt`](metrics/04-tail-latency.md#tail_rtt) | reqresp: round trip time of a request, 95th percentile, microseconds |
| `rtt_us_p99` | number | microseconds | [`rtt`](metrics/03-latency.md#rtt), [`tail_rtt`](metrics/04-tail-latency.md#tail_rtt) | reqresp: round trip time of a request, 99th percentile, microseconds |
| `rtt_us_p999` | number | microseconds | [`rtt`](metrics/03-latency.md#rtt), [`tail_rtt`](metrics/04-tail-latency.md#tail_rtt) | reqresp: round trip time of a request, 99.9th percentile, microseconds |
| `rtt_us_max` | number | microseconds | [`rtt`](metrics/03-latency.md#rtt), [`tail_rtt`](metrics/04-tail-latency.md#tail_rtt), [`request_recovery_time`](metrics/06-recovery.md#request_recovery_time) | reqresp: round trip time of a request, maximum, microseconds |
| `rtt_intended_count` | integer | samples | [`latency_from_intended_time`](metrics/03-latency.md#latency_from_intended_time) | reqresp, open loop: time from the intended send time of a request to its response (no samples in a closed loop), samples |
| `rtt_intended_us_mean` | number | microseconds | [`latency_from_intended_time`](metrics/03-latency.md#latency_from_intended_time) | reqresp, open loop: time from the intended send time of a request to its response (no samples in a closed loop), mean, microseconds |
| `rtt_intended_us_p50` | number | microseconds | [`latency_from_intended_time`](metrics/03-latency.md#latency_from_intended_time) | reqresp, open loop: time from the intended send time of a request to its response (no samples in a closed loop), median, microseconds |
| `rtt_intended_us_p90` | number | microseconds | [`latency_from_intended_time`](metrics/03-latency.md#latency_from_intended_time) | reqresp, open loop: time from the intended send time of a request to its response (no samples in a closed loop), 90th percentile, microseconds |
| `rtt_intended_us_p95` | number | microseconds | [`latency_from_intended_time`](metrics/03-latency.md#latency_from_intended_time) | reqresp, open loop: time from the intended send time of a request to its response (no samples in a closed loop), 95th percentile, microseconds |
| `rtt_intended_us_p99` | number | microseconds | [`latency_from_intended_time`](metrics/03-latency.md#latency_from_intended_time) | reqresp, open loop: time from the intended send time of a request to its response (no samples in a closed loop), 99th percentile, microseconds |
| `rtt_intended_us_p999` | number | microseconds | [`latency_from_intended_time`](metrics/03-latency.md#latency_from_intended_time) | reqresp, open loop: time from the intended send time of a request to its response (no samples in a closed loop), 99.9th percentile, microseconds |
| `rtt_intended_us_max` | number | microseconds | [`latency_from_intended_time`](metrics/03-latency.md#latency_from_intended_time) | reqresp, open loop: time from the intended send time of a request to its response (no samples in a closed loop), maximum, microseconds |
| `retransmitted_bytes_share` | number | ratio | [`retransmitted_share`](metrics/07-protocol-overhead.md#retransmitted_share) | Share of the datagram bytes the library decided to send that were retransmissions of data (counted before this peer's fault filter: a dropped retransmission counts, a duplicate does not) |
| `request_recovery_known` | boolean | flag | [`request_recovery_time`](metrics/06-recovery.md#request_recovery_time) | reqresp with a scripted fault (--script, --outage): the filter dropped a datagram and a request took a retransmission timeout or more, so request_recovery_ms is a measurement (false: not measured, the value is 0) |
| `request_recovery_ms` | number | milliseconds | [`request_recovery_time`](metrics/06-recovery.md#request_recovery_time) | Milliseconds from the last datagram the fault filter dropped to the completion of the latest request that took a retransmission timeout or more (never negative when known) |
| `reassembly_bytes_peak` | integer | bytes | [`reassembly_memory`](metrics/08-resources.md#reassembly_memory) | Highest reassembly memory seen in a statistics sample, bytes |
| `drain_completed` | boolean | flag | [`goodput_messages_per_s`](metrics/02-goodput.md#goodput_messages_per_s), [`eventual_completion`](metrics/13-verdicts.md#eventual_completion) | Nothing was pending when the drain ended and the library was quiet |
| `exit_status` | integer | status | [`goodput_messages_per_s`](metrics/02-goodput.md#goodput_messages_per_s) | Process exit status: 0 unless a verdict failed (the verdicts of the run, written by --verdicts) |
| `failure` | string | text |  | The details of the failed verdicts (semicolon separated), empty when the exit status is 0 |
