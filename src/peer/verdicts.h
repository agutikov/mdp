#pragma once

// Run-level correctness verdicts of mdp_peer.
//
// A run ends with one verdict per question the numbers depend on: is what was received intact, was every message
// delivered once, is every sent message accounted for, did the memory stay bounded, did the run reach its end,
// did the library fail, did the clock behave. The verdicts are a function of the evidence below and of nothing
// else: `evaluate()` is the only place a rule is written. The exit status and the label of the rates in the
// summary are derived from the result, and `mdp_peer --evaluate FILE` evaluates the evidence stored in a
// verdict document again (tools/verify_run.py does that after a run), so no two tools can disagree.
//
// A verdict is `pass`, `fail`, `unavailable` (it could not be judged: nothing is claimed) or `not_applicable`
// (this peer has no such role). A run is `eligible` for goodput claims when no verdict failed and the verdicts
// the claim rests on (integrity, unique_delivery, loss_accounting, eventual_completion, no_library_failure) are
// `pass` or `not_applicable`. The verdict never reads the speed of the machine: counts, sets and series
// of progress only.
//
// The field lists below are the schema; docs/verdict-schema.json and docs/metrics/13-verdicts.md are generated
// from them by tools/gen_verdict_docs.py.

#include "field_types.h"

#include <cstdint>
#include <string>
#include <vector>

// NOLINTBEGIN(cppcoreguidelines-macro-usage,modernize-macro-to-enum): the schema version and the field tables are the one
// definition that the code and the generator of the schema read

// Changes with any field added, removed or renamed.
#define MDP_VERDICT_SCHEMA_VERSION 1

// clang-format off

// X(name, description): the verdicts, in the order they are reported.
#define MDP_VERDICTS(X) \
    X(integrity, "Every message the application received is what a peer sent: magic, size, payload checksum and fill pattern. Fails on any message that failed verification.") \
    X(unique_delivery, "Every message of every source was delivered once and none is missing: no duplicate, no gap in the per-source sequence up to the announced end. Fails on a duplicate or a missing sequence number.") \
    X(loss_accounting, "Every message is accounted for: messages sent = confirmed + timed out + ended by a restart + outstanding at stop, none outstanding after the drain, none given up with an unknown outcome, and the application's counts equal the library's. Fails on any broken identity.") \
    X(bounded_memory, "Resident memory and the library's queue gauges stay within their configured limits plus a stated slack, and the memory not explained by the gauges does not grow over the last third of the run (a fit against progress, never against time).") \
    X(eventual_completion, "The drain reached the end: nothing pending, every expected source announced its end and everything announced arrived, the library's gauges are zero and the library stopped quiet.") \
    X(no_library_failure, "The library did not stop with an error, no send failed, and it reported no misuse of its own windows (nothing it says can be trusted after that).") \
    X(clock_sane, "The clocks did not step or run backwards during the run: the monotonic clock never decreases and the real-time clock follows it within the stated step limit between consecutive samples.")

// X(name, type, description): the evidence a verdict is a function of (type: u unsigned integer, d number,
// s string, b boolean). Counts are those of the application (mdp_peer) unless named lib_*.
#define MDP_EVIDENCE_FIELDS(X) \
    X(role, s, "sender, receiver or both, as in the summary") \
    X(verify, b, "Payload verification was on") \
    X(receives_load, b, "The peer receives load messages (role receiver or both): integrity and unique_delivery apply") \
    X(completion_defined, b, "The run has an end to reach: the peer sends, or waits for expected sources") \
    X(expect_sources, u, "Sources expected to announce their end (--expect-sources, 0: none)") \
    X(expected_sources_met, b, "Every expected source announced its end and everything it announced arrived") \
    X(rx_messages, u, "Messages the application received from the library, all kinds") \
    X(rx_verified, u, "Good load messages received, once each") \
    X(rx_mismatches, u, "Messages that failed verification") \
    X(rx_duplicates, u, "Good messages received more than once") \
    X(rx_control, u, "End-of-stream markers received, first copies") \
    X(rx_missing, u, "Sequence numbers missing from the streams received (up to the announced end, else up to the highest seen)") \
    X(app_sent, u, "Messages of every kind the application handed to send() and the library accepted") \
    X(app_confirmed, u, "Of them, messages the peer confirmed as received") \
    X(app_timed_out, u, "Of them, messages the library gave up: outcome unknown") \
    X(app_restarted, u, "Of them, messages ended because the peer started a new run: outcome unknown") \
    X(app_refused, u, "Of them, messages a closing peer refused: known not delivered") \
    X(outstanding_at_stop, u, "Of them, messages with no outcome when the run stopped") \
    X(requests_sent, u, "reqresp: requests sent") \
    X(responses_received, u, "reqresp: good responses received") \
    X(lib_messages_delivered, u, "Library counter messages_delivered at the end") \
    X(lib_confirmed_received, u, "Library counter messages_confirmed_received at the end") \
    X(lib_timed_out, u, "Library counters messages_timed_out and messages_datagram_exceeds_mtu (a path that cannot carry a datagram) at the end: messages given up, outcome unknown") \
    X(lib_peer_restarted, u, "Library counter messages_peer_restarted at the end") \
    X(lib_refused, u, "Library counter messages_refused_by_peer at the end") \
    X(lib_window_anomalies, u, "Library counter window_anomalies at the end") \
    X(drain_completed, b, "Nothing was pending, no response owed and every expected source complete when the drain ended") \
    X(library_quiet, b, "The library reported quiet when stopped with a drain") \
    X(drain_pending_transmissions, u, "Gauge pending_transmissions at the end of the drain") \
    X(drain_incomplete_messages, u, "Gauge incomplete_messages at the end of the drain") \
    X(drain_reassembly_bytes, u, "Gauge reassembly_bytes at the end of the drain") \
    X(drain_delivery_queue_length, u, "Gauge delivery_queue_length at the end of the drain") \
    X(library_failed, b, "The library stopped with an error") \
    X(library_errors, s, "Errors the library or its use reported, semicolon separated") \
    X(limit_rx_queue, u, "Configured max_rx_queue") \
    X(limit_reassembly_bytes, u, "Reassembly memory in effect (max_reassembly_bytes, or its default)") \
    X(limit_incomplete_messages, u, "Configured max_incomplete_messages") \
    X(limit_enqueued_messages, u, "Configured max_enqueued_messages (per peer)") \
    X(rss_slack_bytes, u, "Slack of the memory checks: growth of the unexplained resident memory over the last third of the run, and the margin over the hard bound, bytes") \
    X(rss_limit_bytes, u, "Hard limit of the resident memory, bytes (0: derived from the configured limits, see the bound in the page of the verdicts)") \
    X(message_bytes_mean, u, "Mean payload bytes of the load messages sent and received (the unit of the memory the gauges explain)") \
    X(message_bytes_max, u, "Largest payload bytes of a message sent or received") \
    X(clock_step_limit_ns, u, "Largest difference between the steps of the real-time and the monotonic clock between two samples, nanoseconds (plus 0.1 % of the interval)") \
    X(rss_available, b, "The resident memory was readable (/proc/self/statm); false: rss_bytes of the samples are 0 and mean nothing")

// X(name, type, description): one sample of the series; taken every 1024 messages of progress (or at the latest
// every 50 ms), fewer than 4096 kept (every second sample is dropped when full, and the stride doubles).
#define MDP_SAMPLE_FIELDS(X) \
    X(mono_ns, u, "Monotonic clock, nanoseconds") \
    X(real_ns, u, "Real-time clock, nanoseconds since the epoch, read between two reads of the monotonic clock") \
    X(progress, u, "Load messages sent plus load messages received so far") \
    X(rss_bytes, u, "Resident memory of the process, bytes") \
    X(pending_transmissions, u, "Gauge pending_transmissions (all peers)") \
    X(delivery_queue_length, u, "Gauge delivery_queue_length") \
    X(incomplete_messages, u, "Gauge incomplete_messages") \
    X(reassembly_bytes, u, "Gauge reassembly_bytes") \
    X(pending_confirmations, u, "Gauge pending_confirmations (all peers): the entries the library keeps to confirm what it received and to repeat what the application took") \
    X(peers, u, "Peers of the instance")

// NOLINTEND(cppcoreguidelines-macro-usage,modernize-macro-to-enum)
// clang-format on

namespace peer {

// What one confirmation entry of the library costs in memory, bytes (see the page of the verdicts): the library keeps a
// node in an ordered map by id and one in an ordered set by due time, each 56 bytes asked of the allocator, which
// hands out 64. `confirmation_cost` (tests) holds this number to the library's own structure.
constexpr uint64_t confirmation_entry_bytes = 128;

// NOLINTBEGIN(readability-redundant-member-init): the braces also zero the numbers
struct sample
{
#define X(name, type, desc) MDP_FIELD_##type name{};
    MDP_SAMPLE_FIELDS(X)
#undef X
};

struct run_evidence
{
#define X(name, type, desc) MDP_FIELD_##type name{};
    MDP_EVIDENCE_FIELDS(X)
#undef X
    std::vector<sample> series;
};
// NOLINTEND(readability-redundant-member-init)

struct verdict_result
{
    std::string status;
    std::string detail;
};

struct verdict_set
{
#define X(name, desc) verdict_result name;
    MDP_VERDICTS(X)
#undef X
};

struct verdict_document
{
    // unused-symbol-ok: written into the verdict document by Glaze reflection
    uint64_t verdict_schema = MDP_VERDICT_SCHEMA_VERSION;
    bool eligible = false;
    std::vector<std::string> failed;      // names of the verdicts that failed
    std::vector<std::string> unavailable; // names of the verdicts that could not be judged
    verdict_set verdicts;
    run_evidence evidence;
};

// The names of the verdicts, in report order.
const std::vector<std::string>& verdict_names();
// The result of the verdict `name`.
const verdict_result& verdict_by_name(const verdict_set& v, const std::string& name);

// The verdicts of the evidence, and whether the run is eligible for goodput claims. Pure: the same evidence gives
// the same document.
verdict_document evaluate(const run_evidence& e);

// The exit status the verdicts call for: 0, or 1 when any verdict failed.
int exit_status_of(const verdict_document& d);
// "reason; reason" of the failed verdicts, in report order (empty when none failed): the summary's `failure`.
std::string failure_text(const verdict_document& d);
// One line: "integrity pass, unique_delivery pass, ..." and whether the run is eligible.
std::string verdict_line(const verdict_document& d);

// The JSON form of the document (schema docs/verdict-schema.json); `read_evidence` reads the evidence of a
// document written by write_verdicts (other members are ignored) and returns false with `error` set when it cannot.
std::string write_verdicts(const verdict_document& d);
bool read_evidence(const std::string& json, run_evidence& out, std::string& error);

} // namespace peer
