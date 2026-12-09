#pragma once

/*
 * MDP statistics: counters and gauges of one instance and of each of its
 * peers, and their machine-readable forms.
 *
 * context::stats_snapshot() returns a copy taken between two pieces of the
 * engine's work. Counters only grow; each is a relaxed atomic updated by the thread
 * that owns the event, so the fields of one snapshot are not taken at the same
 * instant (a snapshot of a running instance may show a packet in `tx_packets`
 * before it shows it in its class). Gauges say how much state exists now.
 *
 * Packet classes. Every datagram handed to the kernel is one of data,
 * confirmation (service packet with confirmation entries), heartbeat
 * (service packet carrying only the watermark) or closing (the notice of an
 * instance that is stopping). Every datagram received is
 * one of those, `other` (a service packet of an unknown type) or `malformed`,
 * so that
 *   tx_packets = tx_data + tx_confirmation + tx_heartbeat + tx_closing
 *   rx_packets = rx_data + rx_confirmation + rx_heartbeat + rx_closing + rx_other + rx_malformed
 * and the same for bytes. Bytes are whole datagrams, header included.
 * Malformed datagrams are counted by reason (exactly one reason each) and
 * dropped: they are never read beyond the bytes received, never confirmed and
 * never delivered.
 *
 * Per-peer counters count the datagrams attributed to that peer: the received
 * ones that were dispatched to a handler that identifies the peer, and the sent
 * ones that were addressed to a known peer. The sum over peers can be smaller
 * than the instance total: `rx_other` and any malformed datagram from an address
 * that is not a known peer carry no peer (a malformed datagram never creates one).
 *
 * Latency histograms (config::latency_histograms, off by default). The library
 * stamps `steady_clock` readings it already takes: the send() call, the moment
 * the engine takes a message from its queue for the first datagram, the
 * moment the engine handles the peer's confirmation (event
 * delivered), the moment a received message enters the receive queue and
 * the moment receive() returns it. The differences are kept in fixed-memory
 * log-linear histograms (mdp/histogram.h, each percentile within 12.5 % above the
 * true value) per peer and for the instance, summarised in `latency`. Messages that were not confirmed
 * (timed out, ended by a restart, refused by a closing peer) are in none of the sender-side histograms.
 * With the histograms off every summary is zero and `latency_histograms` is false:
 * a zero then means "not measured".
 *
 * Message trace (config::message_trace_capacity, 0 = off): a ring of the
 * last records, one per message that reached an outcome at the sender (confirmed,
 * timed out, ended by a restart, refused by a closing peer) and one per message handed out by receive() or take(),
 * with the same stamps; older records are overwritten and counted. Read with
 * context::message_trace().
 *
 * Where the library decides to send. The counters `tx_decided_*` are taken when the sender
 * prepares a datagram, before the packet filter: a datagram the filter drops is in them, a
 * datagram it duplicates is counted once (the copy is not a decision to send). Without a filter
 * they equal the `tx_*` counters of what was handed to the kernel; `tx_decided_retransmission_*`
 * are the data datagrams sent again, the bytes of which divided by `tx_decided_bytes` are the
 * retransmitted share.
 *
 * Recovery distributions (config::recovery_histograms, off by default), per peer and for the
 * instance, in `recovery`:
 *   retransmission_latency  per retransmission of a data datagram: the time since the
 *                           datagram's previous transmission (by its timer never below the
 *                           retransmission timeout in force; an early one comes before it, and the
 *                           timer after an early one is timed from the transmission before that)
 *   retry_count             per message that reached an outcome at the sender (confirmed, timed
 *                           out, ended by a restart): how many data datagrams were sent again
 *                           (the blocks of a larger message together)
 *   block_retry_count       per block of such a larger message: how many times it was sent again
 *   recovery_time           per recovery episode, in nanoseconds: from the first transmission of
 *                           a datagram that had to be sent again to the confirmation that left no
 *                           message with a retransmission outstanding; an episode in which a message
 *                           was given up is counted in `episodes_unrecovered` instead
 *   reorder_distance        per new message that arrived with an id below the highest seen
 *                           (`reordered_seen`): highest id seen minus its id
 * The distributions are fixed-memory histograms (mdp/histogram.h): values below 8 are exact,
 * larger ones are percentiles within the histogram's bound. With the key off every summary is
 * zero and `recovery_histograms` is false: a zero then means "not measured".
 *
 * Output formats (docs/stats-schema.json is generated from this file):
 *   stats_to_json()      one JSON document per snapshot
 *   stats_csv_writer     CSV time series, one instance row and one row per peer
 *                        per call to write(); counters and gauges only (the
 *                        latency summaries are in the JSON document)
 */

#include <cstdint>
#include <iosfwd>
#include <memory>
#include <string>
#include <vector>

// NOLINTBEGIN(cppcoreguidelines-macro-usage,modernize-macro-to-enum): the schema version and the field tables are the
// one definition that the structures below, the writers and the schema generator read
// Version of the JSON document and of the CSV column set. Changes with any
// field added, removed or renamed.
#define MDP_STATS_SCHEMA_VERSION 16

// clang-format off

// Counters kept for the instance and for every peer: X(name, description).
#define MDP_COUNTERS(X) \
    X(tx_packets, "Datagrams sent") \
    X(tx_bytes, "Bytes sent, headers included") \
    X(tx_data_packets, "Data datagrams sent (messages that fit one datagram, and blocks of larger ones)") \
    X(tx_data_bytes, "Bytes of data datagrams sent") \
    X(tx_confirmation_packets, "Confirmation datagrams sent") \
    X(tx_confirmation_bytes, "Bytes of confirmation datagrams sent") \
    X(tx_heartbeat_packets, "Heartbeat datagrams sent") \
    X(tx_heartbeat_bytes, "Bytes of heartbeat datagrams sent") \
    X(tx_closing_packets, "Closing notices sent (service datagrams telling a peer this instance is stopping and which message ids it refused)") \
    X(tx_closing_bytes, "Bytes of closing notices sent") \
    X(rx_packets, "Datagrams received") \
    X(rx_bytes, "Bytes received, headers included") \
    X(rx_data_packets, "Well-formed data datagrams received") \
    X(rx_data_bytes, "Bytes of well-formed data datagrams received") \
    X(rx_confirmation_packets, "Well-formed confirmation datagrams received") \
    X(rx_confirmation_bytes, "Bytes of well-formed confirmation datagrams received") \
    X(rx_heartbeat_packets, "Well-formed heartbeat datagrams received") \
    X(rx_heartbeat_bytes, "Bytes of well-formed heartbeat datagrams received") \
    X(rx_closing_packets, "Well-formed closing notices received") \
    X(rx_closing_bytes, "Bytes of well-formed closing notices received") \
    X(rx_other_packets, "Service datagrams of an unknown type received") \
    X(rx_other_bytes, "Bytes of service datagrams of an unknown type received") \
    X(rx_malformed_packets, "Malformed datagrams received (sum of the reasons)") \
    X(rx_malformed_bytes, "Bytes of malformed datagrams received") \
    X(malformed_short_header, "Malformed: datagram shorter than the message header") \
    X(malformed_size_exceeds_datagram, "Malformed: declared size larger than the bytes received") \
    X(malformed_confirmation_size, "Malformed: size of a confirmation or closing notice is not a multiple of 8, below its minimum (confirmation 16, closing notice 8) or above block_size") \
    X(malformed_flags, "Malformed: illegal flag combination or reserved field") \
    X(malformed_checksum, "Malformed: checksum mismatch") \
    X(malformed_id, "Malformed: message id 0 or beyond the id space") \
    X(malformed_empty_message, "Malformed: data message of size 0") \
    X(malformed_block, "Malformed: block datagram or blocks entry that contradicts itself (empty block, block index beyond the message, bitmap beyond the datagram)") \
    X(messages_sent, "Data datagrams handed to the kernel (a large message is one per block)") \
    X(messages_received, "Data datagrams received, packet level (duplicates and blocks included)") \
    X(blocks_sent, "Block datagrams of larger messages handed to the kernel, retransmissions included") \
    X(blocks_retransmitted, "Block datagrams sent again (a subset of blocks_sent)") \
    X(blocks_received, "Well-formed block datagrams received") \
    X(blocks_duplicate, "Blocks dropped because the block was already present (the progress report is repeated)") \
    X(blocks_mismatch, "Blocks dropped because the message size or block length differs from the earlier blocks of the message") \
    X(blocks_oversized, "Blocks of a new message dropped because it exceeds max_message_size") \
    X(blocks_dropped_limit, "Blocks of a new message dropped unconfirmed because max_incomplete_messages or max_reassembly_bytes was reached") \
    X(reassemblies_expired, "Incomplete messages released after reassembly_timeout without a new block") \
    X(messages_delivered, "Messages handed to the application by receive() or batch_receiver::take()") \
    X(messages_confirmed, "Messages we sent that the peer confirmed (event delivered)") \
    X(messages_timed_out, "Messages abandoned after the retransmission limit") \
    X(messages_peer_restarted, "Messages ended because the peer started a new run before confirming them (outcome unknown)") \
    X(messages_refused_by_peer, "Messages ended because the peer was closing and refused them (known not delivered: the peer did not store them)") \
    X(messages_refused_closing, "Data datagrams of new messages refused while this instance is closing: not stored, not confirmed (a retransmission counts again)") \
    X(peers_refused_closing, "Datagrams from an address with no peer record dropped while this instance is closing: no record is made, nothing is sent") \
    X(messages_dropped_at_stop, "Confirmed messages still in the delivery queue when stop() ran out of time for the application: dropped, never returned by receive() or take()") \
    X(messages_datagram_exceeds_mtu, "Messages ended because a datagram to the peer was larger than the path MTU (outcome unknown)") \
    X(datagrams_refused_mtu, "Datagrams the kernel refused as larger than the path MTU (EMSGSIZE): not sent, never fragmented") \
    X(peers_refused_limit, "Datagrams from an address with no peer record dropped, and connect() calls refused, because max_peers peers exist or the memory of one more is not free (instance only)") \
    X(messages_refused_memory, "Messages send() or claim() refused with queue_full because the memory of the instance had no message slot, or no room for a larger message, for the peer") \
    X(window_span_dropped, "Data datagrams dropped unconfirmed because their id is more above the peer's watermark than the window's span (memory.span) holds: the sender repeats them") \
    X(peers_refused_mtu, "Times a peer was refused for data because the largest datagram does not fit the path to it (connect(), first contact, or a datagram refused by the kernel)") \
    X(retransmissions_data, "Data message retransmissions") \
    X(tx_decided_packets, "Datagrams the sender decided to send, counted before the packet filter (a dropped one is in it, a duplicate is not)") \
    X(tx_decided_bytes, "Bytes of those datagrams, headers included") \
    X(tx_decided_retransmission_packets, "Data datagrams among them that were sent again") \
    X(tx_decided_retransmission_bytes, "Bytes of those data datagrams, headers included") \
    X(tx_decided_early_retransmission_packets, "Of tx_decided_retransmission_packets: sent again before their timer because later ones were confirmed (early_retransmission_distance)") \
    X(confirmations_ignored, "Confirmation entries for messages that were not waiting for one") \
    X(window_anomalies, "Sender window misuse detected (non-monotone ids or watermark); nothing is claimed") \
    X(retransmissions_confirmation, "Confirmation entries sent again") \
    X(duplicates_dropped, "Duplicate data messages dropped (their confirmation is repeated)") \
    X(stale_dropped, "Data messages dropped because the peer's watermark had passed them") \
    X(rx_queue_full, "Data messages dropped unconfirmed because the delivery queue was full") \
    X(filter_tx_dropped, "Datagrams the packet filter dropped on the way out") \
    X(filter_rx_dropped, "Datagrams the packet filter dropped on the way in") \
    X(filter_corrupted, "Datagrams the packet filter changed by one bit (either direction)") \
    X(filter_duplicated, "Datagrams the packet filter duplicated (either direction)") \
    X(filter_delayed, "Datagrams the packet filter delayed (either direction, copies included)") \
    X(peers_evicted, "Idle peers removed from the peer table (instance only)") \
    X(peers_restarted, "Times a peer was recognised as a new run (a greater incarnation): its old state was dropped") \
    X(stale_incarnation, "Confirmations dropped because they come from an older run of the peer or answer an older run of this instance") \
    X(reordered_seen, "New data messages that arrived with an id below the highest seen")

// Counters of the instance's socket calls: batch fill is datagrams / calls.
#define MDP_IO_COUNTERS(X) \
    X(recvmmsg_calls, "recvmmsg() calls that returned datagrams") \
    X(recvmmsg_datagrams, "Datagrams returned by recvmmsg()") \
    X(sendmmsg_calls, "sendmmsg() calls that sent datagrams") \
    X(sendmmsg_datagrams, "Datagrams sent by sendmmsg()")

// Sizes of the instance's socket and of its datagrams (instance only, fixed after construction): the
// buffer sizes the kernel gave the socket, read back after setting them, and the datagram size
// against the MTU: X(name, description).
#define MDP_SOCKET_SIZES(X) \
    X(socket_receive_buffer, "Receive buffer size in bytes the kernel accepted for the socket (SO_RCVBUF read back; Linux caps the request at net.core.rmem_max)") \
    X(socket_send_buffer, "Send buffer size in bytes the kernel accepted for the socket (SO_SNDBUF read back; Linux caps the request at net.core.wmem_max)") \
    X(max_datagram_on_wire, "Largest datagram on the wire in bytes: IPv4 and UDP headers (28), the datagram header (20) and block_size; the MTU of every path must be at least this, IP never fragments") \
    X(interface_mtu, "MTU in bytes of the interface the instance is bound to; 0 when it is bound to all addresses or the MTU is not known")

// Gauges kept for every peer, summed for the instance.
#define MDP_GAUGES(X) \
    X(pending_transmissions, "Sent messages waiting for a confirmation") \
    X(pending_confirmations, "Confirmation entries we owe the peer: not yet passed by its watermark") \
    X(incomplete_messages, "Messages being reassembled (received in part, not complete)") \
    X(reassembly_bytes, "Memory held by the messages being reassembled: message sizes and bitmaps") \
    X(delivery_queue_length, "Received messages waiting for receive() or take(), the views taken and not released, and what receive() took behind them")

// Peer-only gauges.
#define MDP_PEER_GAUGES(X) \
    X(ccmid, "Watermark we announce to the peer: every message id up to it is confirmed, given up or refused (complete_confirmed_msg_id)") \
    X(pccmid, "Watermark announced by the peer (peers_complete_confirmed_msg_id)") \
    X(path_mtu, "MTU in bytes of the route to the peer, as found at connect() or at the first datagram from it; 0 when not known") \
    X(mtu_refused, "1 while the peer is refused for data because the largest datagram does not fit the path to it, else 0")

// The latency kinds: X(name, description). Times are differences of steady_clock readings.
#define MDP_LATENCY_KINDS(X) \
    X(queue_wait, "Messages the peer confirmed: send() call to the start of the round of sends that took the message from the queue for its first datagram (the call itself if it came later)") \
    X(confirm, "Messages the peer confirmed: send() call to the handling of the peer's confirmation (retransmissions included; the application sees the event later, at poll_events())") \
    X(network, "Messages the peer confirmed: first transmission to the handling of the confirmation (confirm = queue_wait + network for every message)") \
    X(receive_wait, "Messages handed out by receive() or take(): entry into the receive queue to the return of the call")

// The summary of one latency kind: X(name, description).
#define MDP_LATENCY_FIELDS(X) \
    X(count, "Samples") \
    X(sum_ns, "Sum of the samples, nanoseconds (exact)") \
    X(p50_ns, "Median, nanoseconds (never below, less than 12.5 % above the true value)") \
    X(p95_ns, "95th percentile, nanoseconds") \
    X(p99_ns, "99th percentile, nanoseconds") \
    X(p999_ns, "99.9th percentile, nanoseconds") \
    X(max_ns, "Largest sample, nanoseconds (exact)")

// The recovery distributions of times (nanoseconds, summarised like the latencies) and of counts:
// X(name, description).
#define MDP_RECOVERY_TIMES(X) \
    X(retransmission_latency, "Per retransmission of a data datagram: time since its previous transmission, nanoseconds (the retransmission timeout in force or more, an early one less)") \
    X(recovery_time, "Per recovery episode: first transmission of a datagram that had to be sent again to the confirmation that left no retransmitted message outstanding, nanoseconds")

#define MDP_RECOVERY_COUNTS(X) \
    X(retry_count, "Per message that reached an outcome at the sender (confirmed, timed out, ended by a restart): data datagrams sent again, the blocks of a larger message together") \
    X(block_retry_count, "Per block of a message larger than one datagram that reached an outcome: times it was sent again") \
    X(reorder_distance, "Per new message that arrived with an id below the highest seen: highest id seen minus its id")

// The summary of a distribution of counts: X(name, description).
#define MDP_COUNT_FIELDS(X) \
    X(count, "Samples") \
    X(sum, "Sum of the samples (exact)") \
    X(p50, "Median (exact below 8, never below and less than 12.5 % above the true value otherwise)") \
    X(p95, "95th percentile") \
    X(p99, "99th percentile") \
    X(p999, "99.9th percentile") \
    X(max, "Largest sample (exact)")

// Plain counts of the recovery section: X(name, description).
#define MDP_RECOVERY_SCALARS(X) \
    X(episodes_unrecovered, "Recovery episodes in which a message was given up or ended by a restart before its retransmission was confirmed")

// The memory of the instance (gauges, bytes unless said; config::memory_limit, docs/memory.md): X(name, description).
// All of it is taken when the context is made; what is "in use" is a part of it handed out, never a new allocation.
#define MDP_MEMORY_FIELDS(X) \
    X(limit_bytes, "config::memory_limit") \
    X(region_bytes, "The region taken at the start, every page written (the limit rounded down to what the parts take)") \
    X(start_ns, "Time to map and write the region, nanoseconds") \
    X(used_bytes, "Bytes of the region handed out now: the fixed rings, the peers' parts, the slots, the blocks of larger messages, their records and the nodes in use") \
    X(peers_max, "config::max_peers") \
    X(peers_in_use, "Parts of the region held by peer records now") \
    X(peers_high_water, "Most parts held at once") \
    X(peer_unit_bytes, "One peer's part: its windows, queues and tables") \
    X(max_message_size, "The largest message the receiver accepts: config::max_message_size, lowered when memory_limit holds less (a sixteenth of it)") \
    X(max_send_message_size, "The largest message send() and claim_message() admit: max_message_size and what one peer can hold of the send blocks (its guarantee and all that is shared)") \
    X(span, "Message ids a window of one peer holds above its watermark (a power of two; max_enqueued_packets lowered to it)") \
    X(slots, "Message slots of the pool, all peers") \
    X(slots_in_use, "Slots held by queued, unconfirmed and received messages now") \
    X(slots_high_water, "Most slots held at once") \
    X(slots_refused, "Draws that got fewer slots than asked: send() answered queue_full (the instance has no slot left for the peer)") \
    X(block_bytes, "The distance between two blocks of larger messages: the block size, aligned") \
    X(blocks_send, "Blocks of the pool of messages of several blocks to send, all peers (a sixteenth of the limit)") \
    X(blocks_send_in_use, "Send blocks claimed by the application or held by messages not yet ended, now") \
    X(blocks_send_high_water, "Most send blocks held at once") \
    X(blocks_send_refused, "Claims of blocks that got none: send() or claim_message() answered queue_full (not enough free blocks for the peer now)") \
    X(blocks_reassembly, "Blocks of the pool of messages of several blocks being received, all peers (max_reassembly_bytes in effect)") \
    X(blocks_reassembly_in_use, "Reassembly blocks held by messages being reassembled, or waiting for receive(), take() and release(), now") \
    X(blocks_reassembly_high_water, "Most reassembly blocks held at once") \
    X(blocks_reassembly_refused, "First blocks of a message that found no reassembly block free: dropped unconfirmed, repeated by the sender") \
    X(records_bytes, "The heap of the records of larger messages: their tables of blocks, bitmaps and states") \
    X(records_in_use, "Bytes of it handed out now") \
    X(records_high_water, "Most bytes handed out at once") \
    X(records_refused, "Requests it could not serve: a larger message refused (queue_full) or not reassembled (not confirmed)") \
    X(nodes_bytes, "The part for peer records and the nodes of the peer table") \
    X(nodes_used, "Bytes of it handed out") \
    X(delivery_entries, "Messages the delivery queue holds") \
    X(delivery_blocks_refused, "Messages not queued for lack of a block of delivery memory (the plan makes this impossible; not zero is a defect)")

// The bytes of payload the library copied, by kind (src/mdp/payload_copy.h; tools/check_payload_copies.py holds that no other copy
// of payload bytes is made): X(name, description).
#define MDP_COPY_FIELDS(X) \
    X(in_bytes, "Bytes send() copied into slots and blocks (the sending side; claim() and claim_message() copy none)") \
    X(placed_bytes, "Bytes the engine copied from receive slots into blocks and delivery blocks (the receiving side; the one copy that stays)") \
    X(out_bytes, "Bytes receive() copied into the buffers it returned") \
    X(linearized_bytes, "Bytes linearize() copied into the application's memory")

// The message trace: X(name, description).
#define MDP_TRACE_FIELDS(X) \
    X(capacity, "Records the ring holds (config::message_trace_capacity)") \
    X(records, "Records written since the start, overwritten ones included") \
    X(overwritten, "Records overwritten by newer ones (records minus those still in the ring)")

// clang-format on

namespace mdp {

struct counters
{
#define X(name, desc) uint64_t name = 0;
    MDP_COUNTERS(X)
#undef X
};

struct io_counters
{
#define X(name, desc) uint64_t name = 0;
    MDP_IO_COUNTERS(X)
#undef X
};

struct socket_sizes
{
#define X(name, desc) uint64_t name = 0;
    MDP_SOCKET_SIZES(X)
#undef X
};

struct gauges
{
#define X(name, desc) uint64_t name = 0;
    MDP_GAUGES(X)
#undef X
};

struct latency_summary
{
#define X(name, desc) uint64_t name = 0;
    MDP_LATENCY_FIELDS(X)
#undef X
};

struct latencies
{
#define X(name, desc) latency_summary name;
    MDP_LATENCY_KINDS(X)
#undef X
};

struct count_summary
{
#define X(name, desc) uint64_t name = 0;
    MDP_COUNT_FIELDS(X)
#undef X
};

struct recovery_stats
{
#define X(name, desc) latency_summary name;
    MDP_RECOVERY_TIMES(X)
#undef X
#define X(name, desc) count_summary name;
    MDP_RECOVERY_COUNTS(X)
#undef X
#define X(name, desc) uint64_t name = 0;
    MDP_RECOVERY_SCALARS(X)
#undef X
};

struct memory_stats
{
#define X(name, desc) uint64_t name = 0;
    MDP_MEMORY_FIELDS(X)
#undef X
};

struct copy_stats
{
#define X(name, desc) uint64_t name = 0;
    MDP_COPY_FIELDS(X)
#undef X
};

struct trace_stats
{
#define X(name, desc) uint64_t name = 0;
    MDP_TRACE_FIELDS(X)
#undef X
};

struct peer_stats
{
    uint64_t id = 0;
    std::string address; // ip:port
    mdp::counters counters;
    mdp::gauges gauges;
#define X(name, desc) uint64_t name = 0;
    MDP_PEER_GAUGES(X)
#undef X
    mdp::latencies latency;       // zero when the histograms are off
    mdp::recovery_stats recovery; // zero when the recovery histograms are off
};
// NOLINTEND(cppcoreguidelines-macro-usage,modernize-macro-to-enum)

struct stats
{
    uint32_t schema = MDP_STATS_SCHEMA_VERSION;
    mdp::counters counters; // the instance, all peers and unattributed datagrams
    mdp::io_counters io;
    mdp::socket_sizes socket;
    mdp::gauges gauges;               // sums over the peers
    bool latency_histograms = false;  // config::latency_histograms: when false the summaries are zero
    mdp::latencies latency;           // the instance: all peers, evicted ones included
    bool recovery_histograms = false; // config::recovery_histograms: when false the recovery summaries are zero
    mdp::recovery_stats recovery;     // the instance: all peers, evicted ones included
    mdp::trace_stats trace;
    mdp::memory_stats memory;
    mdp::copy_stats copies;
    uint64_t peer_count = 0;
    std::vector<peer_stats> peers; // in order of creation
};

// How a record of the message trace ended.
// NOLINTNEXTLINE(performance-enum-size): the type of the enum is part of the interface
enum class record_kind
{
    confirmed,            // sent, and the peer confirmed it (event delivered)
    timed_out,            // sent (or kept waiting), given up after the retry limit
    peer_restarted,       // sent, ended because the peer started a new run
    refused_by_peer,      // the peer was closing and refused it: known not delivered
    datagram_exceeds_mtu, // ended because a datagram did not fit the path MTU to the peer
    received,             // handed to the application by receive() or take()
};

const char* to_string(record_kind kind);

// One message of the trace. All times are steady_clock readings in nanoseconds
// since the clock's epoch, the clock an application reads with
// std::chrono::steady_clock::now().time_since_epoch().
struct message_record
{
    record_kind kind = record_kind::confirmed;
    uint64_t peer = 0;
    uint64_t id = 0;         // the id the sender gave the message
    uint64_t size = 0;       // payload bytes
    int64_t sent_ns = 0;     // sent: the send() call; received: the entry into the receive queue
    int64_t first_tx_ns = 0; // sent: the engine took it from the queue (0: it never did); received: 0
    int64_t end_ns = 0;      // sent: the outcome was handled; received: receive() returned it
};

// One JSON document (schema: docs/stats-schema.json), no trailing newline.
std::string stats_to_json(const stats& s);

// CSV time series. The first write() emits the header line. Each write()
// emits one row with scope "instance" and one row per peer with scope "peer".
// Columns (stable order): schema, t_ms, scope, peer, address, the counters,
// the gauges, the peer gauges, the io counters, the socket sizes; cells that do not apply to a
// row are empty. t_ms is the time since the writer was created, in milliseconds; it increases from row to row (a row written in
// the same millisecond as the one before is stamped one later).
// NOLINTNEXTLINE(cppcoreguidelines-special-member-functions): neither copied nor moved
class stats_csv_writer
{
public:
    explicit stats_csv_writer(std::ostream& out);
    ~stats_csv_writer();

    stats_csv_writer(const stats_csv_writer&) = delete;
    stats_csv_writer& operator=(const stats_csv_writer&) = delete;

    void write(const stats& s);

    // The header line (without newline).
    static std::string header();

private:
    struct state;
    std::unique_ptr<state> st_;
};

} // namespace mdp
