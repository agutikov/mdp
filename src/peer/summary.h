#pragma once

// The summary mdp_peer writes at the end of a run: one JSON document (--json)
// and one CSV row (--summary-csv) with the same flat fields. The field list
// below is the schema; docs/peer-summary-schema.json is generated from it by
// tools/gen_peer_schema.py. Its fields are the "summary" of the run record (docs/run-record.md).

#include "field_types.h"

#include <cstdint>
#include <string>
#include <vector>

// NOLINTBEGIN(cppcoreguidelines-macro-usage,modernize-macro-to-enum): the schema version and the field table are the one
// definition that the code and the generator of the schema read

// Changes with any field added, removed or renamed.
#define MDP_PEER_SUMMARY_SCHEMA_VERSION 3

// clang-format off

// X(name, type, unit, scope, description); type: u (unsigned integer), d (number), s (string), b (boolean);
// unit: what one unit of the value is (a word of the list in tools/gen_peer_schema.py); scope: "" (the value means the
// same wherever it is read) or "one_host" (the value is a difference of readings of the clocks of two processes, valid
// only when both ran on one host).
#define MDP_PEER_HISTOGRAM(X, p, what, scope) \
    X(p##_count, u, "samples", scope, what " samples") \
    X(p##_us_mean, d, "microseconds", scope, what " mean, microseconds") \
    X(p##_us_p50, d, "microseconds", scope, what " median, microseconds") \
    X(p##_us_p90, d, "microseconds", scope, what " 90th percentile, microseconds") \
    X(p##_us_p95, d, "microseconds", scope, what " 95th percentile, microseconds") \
    X(p##_us_p99, d, "microseconds", scope, what " 99th percentile, microseconds") \
    X(p##_us_p999, d, "microseconds", scope, what " 99.9th percentile, microseconds") \
    X(p##_us_max, d, "microseconds", scope, what " maximum, microseconds")

#define MDP_PEER_SUMMARY_FIELDS(X) \
    X(schema, u, "version", "", "Summary schema version") \
    X(tool, s, "text", "", "The program that wrote the summary: mdp_peer, or a baseline (udp_mmsg, tcp_framed, iperf2)") \
    X(profile, s, "text", "", "Run profile: iops or bulk") \
    X(pattern, s, "text", "", "Traffic pattern: uni, bi or reqresp") \
    X(role, s, "text", "", "sender (destinations, pattern uni), receiver (no destinations) or both (destinations with pattern bi or reqresp)") \
    X(source_id, u, "number", "", "Source number carried in the payloads this peer sends (--id)") \
    X(listen, s, "text", "", "Bound local endpoint, ip:port") \
    X(destinations, s, "text", "", "Destinations, comma separated, with weights") \
    X(size_spec, s, "text", "", "Message size specification as given or defaulted by the profile") \
    X(rate_spec, s, "text", "", "Rate specification as given (max: not paced)") \
    X(mode, s, "text", "", "open_loop (deadline schedule), closed_loop (bounded outstanding) or receive_only") \
    X(outstanding, u, "messages", "", "Messages in flight at most (0: unbounded)") \
    X(verify, b, "flag", "", "Payloads were checked on receipt") \
    X(seed, u, "number", "", "Seed of the message sizes and of the fault filter") \
    X(checksum, s, "text", "", "Library datagram checksum: crc32c or off") \
    X(library_config, s, "text", "", "Library configuration in force, key=value pairs separated by semicolons") \
    X(requested_duration_s, d, "seconds", "", "Requested generation duration in seconds (0: none)") \
    X(requested_count, u, "messages", "", "Requested number of messages (0: none)") \
    X(warmup_s, d, "seconds", "", "Warm-up left out of the rates, seconds") \
    X(generation_s, d, "seconds", "", "Time messages were generated (receivers: time until the run ended), seconds") \
    X(drain_s, d, "seconds", "", "Time from the end of generation to the end of the drain, seconds") \
    X(run_s, d, "seconds", "", "Total run time, seconds") \
    X(window_s, d, "seconds", "", "Length of the window the rates are computed over, seconds") \
    X(window_basis, s, "text", "", "How the window ends: duration (end of generation), count (last completion) or receive (last verified message)") \
    X(tx_messages, u, "messages", "", "Load messages (data or request) accepted by send()") \
    X(tx_payload_bytes, u, "bytes", "", "Payload bytes of those messages") \
    X(tx_confirmed, u, "messages", "", "Load messages the peer confirmed as received (received_by_peer)") \
    X(tx_delivered_confirmed, u, "messages", "", "Load messages the peer confirmed as delivered to its application") \
    X(tx_timed_out, u, "messages", "", "Messages given up by the library: outcome unknown") \
    X(tx_delivery_timed_out, u, "messages", "", "Messages received by the peer whose delivered confirmation did not arrive in time") \
    X(tx_peer_restarted, u, "messages", "", "Messages ended because the peer started a new run before confirming them: outcome unknown") \
    X(tx_refused, u, "messages", "", "Messages a closing peer refused: known not delivered") \
    X(send_queue_full_retries, u, "calls", "", "send() calls refused with queue_full and tried again") \
    X(late_sends, u, "messages", "", "Open loop: messages sent more than 1 ms after their intended time") \
    X(schedule_lag_max_us, d, "microseconds", "", "Open loop: largest delay of a message behind its intended send time, microseconds") \
    X(requests_sent, u, "requests", "", "reqresp: requests sent") \
    X(responses_received, u, "responses", "", "reqresp: good responses received") \
    X(requests_timed_out, u, "requests", "", "reqresp: requests the library gave up") \
    X(late_responses, u, "responses", "", "reqresp: responses for a request that was not open (given up or answered)") \
    X(responses_sent, u, "responses", "", "reqresp: responses sent by this peer as a responder") \
    X(eos_sent, u, "markers", "", "End-of-stream markers sent") \
    X(rx_messages, u, "messages", "", "Messages received from the library, all kinds") \
    X(rx_verified, u, "messages", "", "Good load messages received (data, request or response), once each") \
    X(rx_verified_bytes, u, "bytes", "", "Payload bytes of those messages") \
    X(rx_mismatches, u, "messages", "", "Messages that failed verification") \
    X(rx_mismatch_checksum, u, "messages", "", "Mismatches: wrong size, checksum or fill") \
    X(rx_mismatch_other, u, "messages", "", "Mismatches: wrong magic, kind, source of a peer, sequence 0 or beyond the announced end") \
    X(rx_duplicates, u, "messages", "", "Good messages received more than once") \
    X(rx_missing, u, "messages", "", "Sequence numbers missing from the streams received (up to the announced end, else up to the highest seen)") \
    X(rx_sources, u, "sources", "", "Sources seen") \
    X(rx_sources_ended, u, "sources", "", "Sources that announced their end of stream") \
    X(delivered_digest, s, "text", "", "Order-independent digest of the good messages received, hexadecimal: equal runs deliver equal sets") \
    X(verification_clean, b, "flag", "", "Verification on, and none of the verdicts integrity, unique_delivery and loss_accounting failed (no mismatch, duplicate, missing message, unknown outcome or broken count)") \
    X(msgs_per_s, d, "messages per second", "", "Messages per second over the window") \
    X(payload_gbytes_per_s, d, "gigabytes per second", "", "Payload gigabytes (10^9 bytes) per second over the window") \
    X(payload_gbit_per_s, d, "gigabits per second", "", "Payload gigabits per second over the window") \
    X(tx_packets_per_s, d, "datagrams per second", "", "Library datagrams sent per second over the window") \
    X(rx_packets_per_s, d, "datagrams per second", "", "Library datagrams received per second over the window") \
    X(rate_source, s, "text", "", "What the rates count: rx_verified (messages received and checked), tx_confirmed (messages the peer confirmed), tx_sent (a baseline sender: messages handed to the transport, nothing confirmed them one by one) or wire_report (a baseline that reports bytes it did not verify)") \
    X(primary_metric, s, "text", "", "The primary metric of the profile: messages_per_s (iops) or payload_gbytes_per_s (bulk)") \
    X(primary_value, d, "number", "", "Its value") \
    X(primary_unit, s, "text", "", "Its unit: msg/s or GB/s") \
    X(primary_label, s, "text", "", "goodput when verified, drained and clean, no verdict failed, the run eligible for goodput claims and counted at the receiver; otherwise wire rate") \
    X(cpu_user_s, d, "seconds", "", "Process user CPU time over the run (getrusage), seconds") \
    X(cpu_system_s, d, "seconds", "", "Process system CPU time over the run (getrusage), seconds") \
    X(cpu_ns_per_msg, d, "nanoseconds per message", "", "Process CPU nanoseconds per message sent plus message received, over the window") \
    X(cpu_ns_per_byte, d, "nanoseconds per byte", "", "Process CPU nanoseconds per payload byte sent plus received, over the window") \
    X(cpu_threads_known, b, "flag", "", "Per-thread CPU times were available (/proc)") \
    X(cpu_recv_thread_s, d, "seconds", "", "CPU time of the library receiver thread, seconds (clock tick resolution)") \
    X(cpu_send_thread_s, d, "seconds", "", "CPU time of the library sender thread, seconds") \
    X(cpu_app_threads_s, d, "seconds", "", "CPU time of the peer's own threads, seconds") \
    MDP_PEER_HISTOGRAM(X, confirm, "Time from send() to the received confirmation,", "") \
    MDP_PEER_HISTOGRAM(X, confirm_intended, "Open loop: time from the intended send time to the received confirmation (no samples in a closed loop),", "") \
    MDP_PEER_HISTOGRAM(X, oneway, "Time from building a message to its receipt (same host clock only),", "one_host") \
    MDP_PEER_HISTOGRAM(X, rtt, "reqresp: round trip time of a request,", "") \
    MDP_PEER_HISTOGRAM(X, rtt_intended, "reqresp, open loop: time from the intended send time of a request to its response (no samples in a closed loop),", "") \
    X(retransmitted_bytes_share, d, "ratio", "", "Share of the datagram bytes the library decided to send that were retransmissions of data (counted before this peer's fault filter: a dropped retransmission counts, a duplicate does not)") \
    X(request_recovery_known, b, "flag", "", "reqresp with a scripted fault (--script, --outage): the filter dropped a datagram and a request took a retransmission timeout or more, so request_recovery_ms is a measurement (false: not measured, the value is 0)") \
    X(request_recovery_ms, d, "milliseconds", "", "Milliseconds from the last datagram the fault filter dropped to the completion of the latest request that took a retransmission timeout or more (never negative when known)") \
    X(reassembly_bytes_peak, u, "bytes", "", "Highest reassembly memory seen in a statistics sample, bytes") \
    X(drain_completed, b, "flag", "", "Nothing was pending when the drain ended and the library was quiet") \
    X(exit_status, u, "status", "", "Process exit status: 0 unless a verdict failed (the verdicts of the run, written by --verdicts)") \
    X(failure, s, "text", "", "The details of the failed verdicts (semicolon separated), empty when the exit status is 0")

// NOLINTEND(cppcoreguidelines-macro-usage,modernize-macro-to-enum)
// clang-format on

namespace peer {

// NOLINTBEGIN(readability-redundant-member-init): the braces also zero the numbers
struct summary
{
#define X(name, type, unit, scope, desc) MDP_FIELD_##type name{};
    MDP_PEER_SUMMARY_FIELDS(X)
#undef X
};
// NOLINTEND(readability-redundant-member-init)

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

} // namespace peer
