#include "memory_plan.h"

#include "blocks.h"
#include "instance.h"
#include "mdp/batch.h"
#include "mdp/config.h"
#include "mdp/messages.h"
#include "mdp/stats.h"
#include "memory.h"
#include "payload_memory.h"
#include "peer.h"
#include "pending_store.h"
#include "receiver.h"
#include "receiver_window.h"
#include "sender_window.h"
#include "states.h"
#include "timing.h"
#include "wire.h"

#include <algorithm>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <stdexcept>
#include <string>

namespace mdp {

namespace {

// Of the memory left after the instance's own parts, the share that the peers' parts may take and, of the limit, the
// shares of the larger messages: a send copy, and the reassembly.
constexpr uint64_t peers_share_divisor = 2;     // the peers' parts take at most half of what is left after the large heap
constexpr uint64_t large_share_divisor = 16;    // each of the reassembly and the send copies: a sixteenth of the limit
constexpr uint64_t large_slack_divisor = 8;     // the heap is that much larger than what is admitted: records, headers, gaps
constexpr uint64_t guaranteed_slots_most = 256; // slots each peer has whatever the others hold
constexpr uint64_t region_granule = memory_region::granule;
constexpr uint64_t smallest_span = 256;
constexpr uint64_t largest_span = 1U << 20U;
constexpr uint64_t node_bytes_per_message = 512; // a message being reassembled: its record and the three sets' nodes
constexpr uint64_t node_bytes_per_block = 128;   // a block sent and not confirmed: a node of the set of deadlines
constexpr uint64_t node_slack = 16U << 10U;
constexpr uint64_t peer_record_node_bytes = 4096; // mdp_peer and its control block, a class of the context's node pool
constexpr uint64_t table_node_bytes = 256;        // the two nodes of the peer table
constexpr uint64_t context_node_slack = 64U << 10U;
constexpr size_t chunk_blocks = 64;           // blocks of a chunk of the delivery blocks (payload_memory.h)
constexpr uint64_t spare_chunks = 3;          // being filled, being read, and one the consumer has not given back
constexpr uint64_t held_per_slot_bytes = 512; // records and iovecs of a datagram slot not counted beyond
constexpr uint64_t round_vector_bytes = 4096;
constexpr uint64_t room_factor = 2; // a batch sender's room: twice what it can hold
constexpr uint64_t bytes_in_mib = 1048576;
constexpr uint64_t most_sender_room = 1048576; // the room of a batch sender is not made for more messages than this

uint64_t pow2(uint64_t n)
{
    return std::bit_ceil(std::max<uint64_t>(n, 1));
}

std::string mib(uint64_t bytes)
{
    return std::to_string(bytes) + " bytes (" + std::to_string((bytes + bytes_in_mib - 1) / bytes_in_mib) + " MiB)";
}

constexpr uint64_t page_bytes = 4096;
constexpr uint64_t kib = 1024;
constexpr uint64_t guarantee_share_divisor = 2; // the peers are guaranteed half of the send blocks, equally

uint64_t slot_stride_of(const config& c)
{
    return message_slots::head_room + payload_memory::on_lines(c.block_size);
}

// The blocks of larger messages a peer has sent and not had confirmed, at most.
uint64_t blocks_in_flight(const config& c, uint64_t span)
{
    return c.max_datagrams_in_flight == 0 ? span : std::min<uint64_t>(c.max_datagrams_in_flight, span);
}

// The ids of a peer the instance, when it closes, keeps to name in a notice: what a round's notices name, twice, and
// never more than the window holds (an id beyond it is not received).
uint64_t refused_ids(const config& c)
{
    return 2 * c.max_closing_datagrams_per_peer * ((c.block_size / wire::word_bytes) - 1);
}

peer_layout layout_for(const config& c, uint64_t span)
{
    peer_layout l;
    l.span = span;
    const uint64_t messages = pow2(c.max_enqueued_messages);
    l.pending_ring = pending_ring::ring_bytes(span);
    l.receiver_ring = receiver_window::ring_bytes(span);
    l.actions = span * (sizeof(sender_window::transmission) + sizeof(sender_window::event));
    l.backlog = span * sizeof(sender_window::transmission);
    l.queues = 2 * messages * sizeof(mdp_peer::queued_message);
    l.completions = messages * sizeof(completion);
    l.slot_lists = ((3 * messages) + slot_pool::batch) * sizeof(std::byte*);
    l.sender_room = room_factor * std::min<uint64_t>(c.max_enqueued_messages, most_sender_room) * sizeof(send_slot);
    l.states = message_states_table::table_bytes(c.max_tracked_messages);
    l.nodes = (c.max_incomplete_messages * node_bytes_per_message) + (blocks_in_flight(c, span) * node_bytes_per_block) +
              (std::min<uint64_t>(refused_ids(c), span) * node_bytes_per_block) + node_slack;
    l.histograms = (c.latency_histograms ? sizeof(latency_set) : 0) + (c.recovery_histograms ? sizeof(recovery_set) : 0);
    return l;
}

// The datagram slots and the vectors of a round: made with `new` when the instance is made.
uint64_t engine_bytes_of(const config& c)
{
    const uint64_t receive_slots =
        c.receive_coalescing ? std::min<uint64_t>(c.receive_slots, receiver_state::coalesced_slots) : c.receive_slots;
    const uint64_t receive_slot =
        c.receive_coalescing ? receiver_state::coalesced_slot_size : datagram_header_size + c.block_size;
    const uint64_t receive_bytes = receive_slots * (receive_slot + held_per_slot_bytes);
    const uint64_t send_bytes = c.send_slots * (datagram_header_size + c.block_size + held_per_slot_bytes);
    // The vectors a round and the application's threads fill: as many entries as a round or a window can have.
    const uint64_t span = std::min<uint64_t>(pow2(c.max_enqueued_packets), largest_span);
    const uint64_t round = (span * (sizeof(sender_window::event) + sizeof(receiver_window::entry_out))) +
                           (c.send_slots * sizeof(mdp_peer::tx_item)) + (c.block_size * 4);
    const uint64_t peers = c.max_peers * (sizeof(void*) + sizeof(void*));
    const uint64_t trace = c.message_trace_capacity * sizeof(message_record);
    const uint64_t histograms =
        (c.latency_histograms ? sizeof(latency_set) : 0) + (c.recovery_histograms ? sizeof(recovery_set) : 0);
    return receive_bytes + send_bytes + round + peers + trace + histograms + round_vector_bytes;
}

} // namespace

uint64_t block_stride_of(uint64_t block_size)
{
    if (block_size % page_bytes == 0) {
        return align_up(block_size, page_bytes);
    }
    return align_up(block_size, block_size % kib == 0 ? kib : memory_alignment);
}

uint64_t peer_layout::bytes() const
{
    uint64_t sum = 0;
    for (const uint64_t part : {
             pending_ring,
             receiver_ring,
             actions,
             backlog,
             queues,
             completions,
             slot_lists,
             sender_room,
             states,
             nodes,
             histograms,
         }) {
        sum += align_up(part, memory_alignment);
    }
    return sum;
}

memory_plan plan_memory(const config& c)
{
    memory_plan p;
    p.limit = c.memory_limit;
    p.peers = c.max_peers;
    p.block_size = c.block_size;
    p.slot_stride = slot_stride_of(c);

    // The parts that do not depend on the division.
    p.engine_bytes = engine_bytes_of(c);
    p.delivery_entries = pow2(c.max_rx_queue);
    p.delivery_chunks = ((c.max_rx_queue + chunk_blocks - 1) / chunk_blocks) + spare_chunks;
    p.delivery_ring_bytes = align_up(p.delivery_entries * sizeof(rx_entry), memory_alignment);
    p.delivery_bytes = p.delivery_ring_bytes + (p.delivery_chunks * chunk_blocks * payload_memory::on_lines(c.block_size));
    p.event_entries = pow2(c.max_pending_events);
    p.event_bytes = align_up(p.event_entries * sizeof(event), memory_alignment);
    p.node_bytes = align_up((c.max_peers * (peer_record_node_bytes + table_node_bytes)) + context_node_slack, memory_alignment);
    const uint64_t fixed = p.engine_bytes + p.delivery_bytes + p.event_bytes + p.node_bytes;

    // The larger messages: a share of the limit for what is sent and for what is reassembled, and a heap a little larger.
    p.reassembly_bytes = std::min<uint64_t>(c.reassembly_limit(), c.memory_limit / large_share_divisor);
    p.send_copy_bytes = c.memory_limit / large_share_divisor;
    p.max_message_size = std::min<uint64_t>({ c.message_size_limit(), p.reassembly_bytes, p.send_copy_bytes });
    // A message being reassembled costs its size and its bitmap of blocks against the reassembly share: the largest message
    // leaves room for the bitmap.
    const auto reassembly_cost = [&](uint64_t size) {
        return size + wire::window_bytes(blocks::block_count(size, c.block_size));
    };
    while (p.max_message_size > 0 && reassembly_cost(p.max_message_size) > p.reassembly_bytes) {
        p.max_message_size -= std::min<uint64_t>(p.max_message_size, reassembly_cost(p.max_message_size) - p.reassembly_bytes);
    }
    // The blocks of the two shares, and a heap for the records of what is in them: the part of the plan that was one heap
    // of the two shares and a ninth more.
    p.block_stride = block_stride_of(c.block_size);
    p.send_blocks = p.send_copy_bytes / p.block_stride;
    p.reassembly_blocks = p.reassembly_bytes / p.block_stride;
    p.send_blocks_guaranteed = p.send_blocks / (guarantee_share_divisor * std::max<uint64_t>(c.max_peers, 1));
    // The most blocks one peer can ever hold is its guarantee and all that is shared: a larger message is never admitted.
    const uint64_t most_blocks = p.send_blocks - ((std::max<uint64_t>(c.max_peers, 1) - 1) * p.send_blocks_guaranteed);
    p.max_send_message_size = std::min<uint64_t>(p.max_message_size, most_blocks * c.block_size);
    p.send_area_bytes = align_up(p.send_blocks * p.block_stride, page_bytes);
    p.reassembly_area_bytes = align_up(p.reassembly_blocks * p.block_stride, page_bytes);
    p.block_list_bytes = align_up(p.send_blocks * sizeof(void*), memory_alignment) +
                         align_up(p.reassembly_blocks * sizeof(void*), memory_alignment);
    p.large_bytes = align_up(((p.reassembly_bytes + p.send_copy_bytes) / large_slack_divisor * (large_slack_divisor + 1)),
                             memory_alignment);
    if (p.large_bytes < p.send_area_bytes + p.reassembly_area_bytes + p.block_list_bytes + page_bytes) {
        throw std::invalid_argument("mdp::config::memory_limit: " + mib(c.memory_limit) +
                                    " leaves a larger message less than one block of " + std::to_string(c.block_size) +
                                    " bytes; the limit has to be larger");
    }
    p.records_bytes = p.large_bytes - p.send_area_bytes - p.reassembly_area_bytes - p.block_list_bytes;
    if (c.memory_limit / large_share_divisor < c.block_size) {
        throw std::invalid_argument("mdp::config::memory_limit: " + mib(c.memory_limit) +
                                    " leaves a larger message less than one block of " + std::to_string(c.block_size) +
                                    " bytes; the limit has to be larger");
    }

    if (fixed + p.large_bytes >= c.memory_limit) {
        throw std::invalid_argument(
            "mdp::config::memory_limit: " + mib(c.memory_limit) + " is smaller than what the keys need before any peer: " +
            mib(fixed + p.large_bytes) + " (datagram slots " + mib(p.engine_bytes) + ", delivery queue " +
            mib(p.delivery_bytes) + ", events " + mib(p.event_bytes) + ", larger messages " + mib(p.large_bytes) +
            "); lower max_rx_queue, receive_slots, send_slots or max_pending_events, or raise the limit");
    }
    if (fixed + p.large_bytes + region_granule >= c.memory_limit) {
        throw std::invalid_argument("mdp::config::memory_limit: " + mib(c.memory_limit) +
                                    " is smaller than what the keys need before any peer");
    }
    const uint64_t left = c.memory_limit - fixed - p.large_bytes - region_granule;

    // The span: the largest power of two the keys allow for which the peers' parts take at most half of what is left.
    const uint64_t most_span = std::min<uint64_t>(pow2(c.max_enqueued_packets), largest_span);
    uint64_t span = most_span;
    while (span > smallest_span && c.max_peers * layout_for(c, span).bytes() > left / peers_share_divisor) {
        span /= 2;
    }
    span = std::max<uint64_t>(span, std::min<uint64_t>(smallest_span, most_span));
    p.span = span;
    p.peer = layout_for(c, span);
    p.peer_unit_bytes = align_up(p.peer.bytes(), memory_alignment);
    p.peers_bytes = c.max_peers * p.peer_unit_bytes;

    // The message slots: what remains, each with its place in the list of free ones.
    p.slots_guaranteed = std::min<uint64_t>(c.max_enqueued_messages, guaranteed_slots_most);
    const uint64_t minimum = c.max_peers * p.slots_guaranteed;
    if (p.peers_bytes + (minimum * (p.slot_stride + sizeof(std::byte*))) > left) {
        throw std::invalid_argument(
            "mdp::config::memory_limit: " + mib(c.memory_limit) + " cannot hold " + std::to_string(c.max_peers) +
            " peers: each needs " + mib(p.peer_unit_bytes) + " for its windows (span " + std::to_string(span) +
            ") and queues, and " + std::to_string(p.slots_guaranteed) + " message slots of " + std::to_string(p.slot_stride) +
            " bytes, " + mib(c.max_peers * (p.peer_unit_bytes + (p.slots_guaranteed * p.slot_stride))) + " together, of the " +
            mib(left) + " left after the instance's own parts; lower max_peers or raise the limit");
    }
    p.slots = (left - p.peers_bytes) / (p.slot_stride + sizeof(std::byte*));
    p.slots_shared = p.slots - minimum;
    p.slot_bytes =
        align_up(p.slots * p.slot_stride, memory_alignment) + align_up(p.slots * sizeof(std::byte*), memory_alignment);

    p.region_bytes = align_up(p.delivery_bytes + p.event_bytes + p.node_bytes + p.peers_bytes + p.large_bytes + p.slot_bytes,
                              region_granule);
    p.total_bytes = p.region_bytes + p.engine_bytes;
    return p;
}

} // namespace mdp
