#pragma once

// The summary mdp_peer writes at the end of a run: one JSON document (--json)
// and one CSV row (--summary-csv) with the same flat fields. The field list
// below is the schema; docs/peer-summary-schema.json is generated from it by
// tools/gen_peer_schema.py.

#include <cstdint>
#include <string>
#include <vector>

// Changes with any field added, removed or renamed.
#define MDP_PEER_SUMMARY_SCHEMA_VERSION 3

// clang-format off

// X(name, type, description); type: u (unsigned integer), d (number), s (string), b (boolean).
#define MDP_PEER_HISTOGRAM(X, p, what) \
    X(p##_count, u, what " samples") \
    X(p##_us_mean, d, what " mean, microseconds") \
    X(p##_us_p50, d, what " median, microseconds") \
    X(p##_us_p90, d, what " 90th percentile, microseconds") \
    X(p##_us_p95, d, what " 95th percentile, microseconds") \
    X(p##_us_p99, d, what " 99th percentile, microseconds") \
    X(p##_us_p999, d, what " 99.9th percentile, microseconds") \
    X(p##_us_max, d, what " maximum, microseconds")

#define MDP_PEER_SUMMARY_FIELDS(X) \
    X(schema, u, "Summary schema version") \
    X(tool, s, "Always mdp_peer") \
    X(profile, s, "Run profile: iops or bulk") \
    X(pattern, s, "Traffic pattern: uni, bi or reqresp") \
    X(role, s, "sender (destinations, pattern uni), receiver (no destinations) or both (destinations with pattern bi or reqresp)") \
    X(source_id, u, "Source number carried in the payloads this peer sends (--id)") \
    X(listen, s, "Bound local endpoint, ip:port") \
    X(destinations, s, "Destinations, comma separated, with weights") \
    X(size_spec, s, "Message size specification as given or defaulted by the profile") \
    X(rate_spec, s, "Rate specification as given (max: not paced)") \
    X(mode, s, "open_loop (deadline schedule), closed_loop (bounded outstanding) or receive_only") \
    X(outstanding, u, "Messages in flight at most (0: unbounded)") \
    X(verify, b, "Payloads were checked on receipt") \
    X(seed, u, "Seed of the message sizes and of the fault filter") \
    X(checksum, s, "Library datagram checksum: crc32c or off") \
    X(library_config, s, "Library configuration in force, key=value pairs separated by semicolons") \
    X(requested_duration_s, d, "Requested generation duration in seconds (0: none)") \
    X(requested_count, u, "Requested number of messages (0: none)") \
    X(warmup_s, d, "Warm-up left out of the rates, seconds") \
    X(generation_s, d, "Time messages were generated (receivers: time until the run ended), seconds") \
    X(drain_s, d, "Time from the end of generation to the end of the drain, seconds") \
    X(run_s, d, "Total run time, seconds") \
    X(window_s, d, "Length of the window the rates are computed over, seconds") \
    X(window_basis, s, "How the window ends: duration (end of generation), count (last completion) or receive (last verified message)") \
    X(tx_messages, u, "Load messages (data or request) accepted by send()") \
    X(tx_payload_bytes, u, "Payload bytes of those messages") \
    X(tx_confirmed, u, "Load messages the peer confirmed as received (received_by_peer)") \
    X(tx_delivered_confirmed, u, "Load messages the peer confirmed as delivered to its application") \
    X(tx_timed_out, u, "Messages given up by the library: outcome unknown") \
    X(tx_delivery_timed_out, u, "Messages received by the peer whose delivered confirmation did not arrive in time") \
    X(tx_peer_restarted, u, "Messages ended because the peer started a new run before confirming them: outcome unknown") \
    X(tx_refused, u, "Messages a closing peer refused: known not delivered") \
    X(send_queue_full_retries, u, "send() calls refused with queue_full and tried again") \
    X(late_sends, u, "Open loop: messages sent more than 1 ms after their intended time") \
    X(schedule_lag_max_us, d, "Open loop: largest delay of a message behind its intended send time, microseconds") \
    X(requests_sent, u, "reqresp: requests sent") \
    X(responses_received, u, "reqresp: good responses received") \
    X(requests_timed_out, u, "reqresp: requests the library gave up") \
    X(late_responses, u, "reqresp: responses for a request that was not open (given up or answered)") \
    X(responses_sent, u, "reqresp: responses sent by this peer as a responder") \
    X(eos_sent, u, "End-of-stream markers sent") \
    X(rx_messages, u, "Messages received from the library, all kinds") \
    X(rx_verified, u, "Good load messages received (data, request or response), once each") \
    X(rx_verified_bytes, u, "Payload bytes of those messages") \
    X(rx_mismatches, u, "Messages that failed verification") \
    X(rx_mismatch_checksum, u, "Mismatches: wrong size, checksum or fill") \
    X(rx_mismatch_other, u, "Mismatches: wrong magic, kind, source of a peer, sequence 0 or beyond the announced end") \
    X(rx_duplicates, u, "Good messages received more than once") \
    X(rx_missing, u, "Sequence numbers missing from the streams received (up to the announced end, else up to the highest seen)") \
    X(rx_sources, u, "Sources seen") \
    X(rx_sources_ended, u, "Sources that announced their end of stream") \
    X(delivered_digest, s, "Order-independent digest of the good messages received, hexadecimal: equal runs deliver equal sets") \
    X(verification_clean, b, "Verification on, and none of the verdicts integrity, unique_delivery and loss_accounting failed (no mismatch, duplicate, missing message, unknown outcome or broken count)") \
    X(msgs_per_s, d, "Messages per second over the window") \
    X(payload_gbytes_per_s, d, "Payload gigabytes (10^9 bytes) per second over the window") \
    X(payload_gbit_per_s, d, "Payload gigabits per second over the window") \
    X(tx_packets_per_s, d, "Library datagrams sent per second over the window") \
    X(rx_packets_per_s, d, "Library datagrams received per second over the window") \
    X(rate_source, s, "What the rates count: rx_verified (messages received and checked) or tx_confirmed (messages the peer confirmed)") \
    X(primary_metric, s, "The primary metric of the profile: messages_per_s (iops) or payload_gbytes_per_s (bulk)") \
    X(primary_value, d, "Its value") \
    X(primary_unit, s, "Its unit: msg/s or GB/s") \
    X(primary_label, s, "goodput when verified, drained and clean, no verdict failed, the run eligible for goodput claims and counted at the receiver; otherwise wire rate") \
    X(cpu_user_s, d, "Process user CPU time over the run (getrusage), seconds") \
    X(cpu_system_s, d, "Process system CPU time over the run (getrusage), seconds") \
    X(cpu_ns_per_msg, d, "Process CPU nanoseconds per message sent plus message received, over the window") \
    X(cpu_ns_per_byte, d, "Process CPU nanoseconds per payload byte sent plus received, over the window") \
    X(cpu_threads_known, b, "Per-thread CPU times were available (/proc)") \
    X(cpu_recv_thread_s, d, "CPU time of the library receiver thread, seconds (clock tick resolution)") \
    X(cpu_send_thread_s, d, "CPU time of the library sender thread, seconds") \
    X(cpu_app_threads_s, d, "CPU time of the peer's own threads, seconds") \
    MDP_PEER_HISTOGRAM(X, confirm, "Time from send() to the received confirmation,") \
    MDP_PEER_HISTOGRAM(X, confirm_intended, "Open loop: time from the intended send time to the received confirmation (no samples in a closed loop),") \
    MDP_PEER_HISTOGRAM(X, oneway, "Time from building a message to its receipt (same host clock only),") \
    MDP_PEER_HISTOGRAM(X, rtt, "reqresp: round trip time of a request,") \
    MDP_PEER_HISTOGRAM(X, rtt_intended, "reqresp, open loop: time from the intended send time of a request to its response (no samples in a closed loop),") \
    X(retransmitted_bytes_share, d, "Share of the datagram bytes the library decided to send that were retransmissions of data (counted before this peer's fault filter: a dropped retransmission counts, a duplicate does not)") \
    X(request_recovery_known, b, "reqresp with a scripted fault (--script, --outage): the filter dropped a datagram and a request took a retransmission timeout or more, so request_recovery_ms is a measurement (false: not measured, the value is 0)") \
    X(request_recovery_ms, d, "Milliseconds from the last datagram the fault filter dropped to the completion of the latest request that took a retransmission timeout or more (never negative when known)") \
    X(reassembly_bytes_peak, u, "Highest reassembly memory seen in a statistics sample, bytes") \
    X(drain_completed, b, "Nothing was pending when the drain ended and the library was quiet") \
    X(exit_status, u, "Process exit status: 0 unless a verdict failed (the verdicts of the run, written by --verdicts)") \
    X(failure, s, "The details of the failed verdicts (semicolon separated), empty when the exit status is 0")

// clang-format on

struct summary
{
#define MDP_FIELD_u uint64_t
#define MDP_FIELD_d double
#define MDP_FIELD_s std::string
#define MDP_FIELD_b bool
#define X(name, type, desc) MDP_FIELD_##type name{};
    MDP_PEER_SUMMARY_FIELDS(X)
#undef X
};

// A stream of one source, for the "sources" array of the JSON document.
struct source_row
{
    uint32_t src = 0;
    std::string stream; // data or response
    uint64_t received = 0, bytes = 0, duplicates = 0, missing = 0, announced = 0;
    bool ended = false;
    std::string digest;
};

// The JSON document: the flat fields, "sources" and the library's own
// statistics document (stats_to_json) under "stats".
std::string summary_to_json(const summary& s, const std::vector<source_row>& sources, const std::string& stats_json);
std::string summary_csv_header();
std::string summary_csv_row(const summary& s);
