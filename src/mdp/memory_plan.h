#pragma once

// The memory plan: from config::memory_limit and the maxima the keys state, how many of each thing the instance has and
// what each costs, computed once, before anything is made (docs/memory.md has the derivation with worked numbers).
// A pure function of the configuration: the instance makes exactly what the plan says, and reports it
// (statistics `memory`).

#include "mdp/config.h"

#include <cstddef>
#include <cstdint>

namespace mdp {

// What one peer's part of the region holds, in bytes of each array; `bytes()` is the part's size.
struct peer_layout
{
    uint64_t span = 0;          // entries of each window's ring (a power of two)
    uint64_t pending_ring = 0;  // the sender window's records
    uint64_t receiver_ring = 0; // the receiver window's records
    uint64_t actions = 0;       // what the sender window says has to happen: retransmissions and events
    uint64_t backlog = 0;       // retransmissions waiting for a datagram of a round
    uint64_t queues = 0;        // from send() to the engine, and the engine's own
    uint64_t completions = 0;   // how batch messages ended
    uint64_t slot_lists = 0;    // the peer's lists of message slots
    uint64_t sender_room = 0;   // the slots a batch sender holds
    uint64_t states = 0;        // message_state() of the last max_tracked_messages
    uint64_t nodes = 0;         // the nodes of the maps and sets of larger messages
    uint64_t histograms = 0;    // latency and recovery sets, when on

    [[nodiscard]] uint64_t bytes() const;
};

struct memory_plan
{
    // What the keys said.
    uint64_t limit = 0;
    uint64_t peers = 0;
    uint64_t block_size = 0;

    // What follows from them, in effect.
    uint64_t span = 0;                   // entries of the rings of the windows of one peer
    uint64_t max_message_size = 0;       // of reassembly (config::max_message_size, lowered when the budget is small)
    uint64_t max_send_message_size = 0;  // of send(): max_message_size and what one peer can hold of the send blocks
    uint64_t reassembly_bytes = 0;       // config::max_reassembly_bytes in effect
    uint64_t slot_stride = 0;            // one message slot: head room and payload
    uint64_t slots = 0;                  // message slots of the pool, all peers
    uint64_t slots_guaranteed = 0;       // each peer can always have this many
    uint64_t slots_shared = 0;           // the rest, first come first served
    uint64_t block_stride = 0;           // one block of a larger message: its payload, aligned
    uint64_t send_blocks = 0;            // blocks of the messages to send, all peers
    uint64_t send_blocks_guaranteed = 0; // each peer can always hold this many
    uint64_t reassembly_blocks = 0;      // blocks of the messages being reassembled or waiting for the application
    uint64_t delivery_entries = 0;       // the delivery queue's ring
    uint64_t delivery_chunks = 0;        // of 64 blocks
    uint64_t event_entries = 0;          // the ring of events

    // Bytes.
    uint64_t engine_bytes = 0;        // datagram slots and the vectors of a round: made with `new` at start
    uint64_t delivery_ring_bytes = 0; // the ring of entries
    uint64_t delivery_bytes = 0;      // ring and blocks
    uint64_t event_bytes = 0;
    uint64_t node_bytes = 0;      // peer records and the nodes of the peer table
    uint64_t peer_unit_bytes = 0; // one peer's part
    uint64_t peers_bytes = 0;
    uint64_t send_copy_bytes = 0;       // the share of the limit for the blocks of larger messages to send
    uint64_t send_area_bytes = 0;       // the send blocks (a multiple of the page)
    uint64_t reassembly_area_bytes = 0; // the reassembly blocks (a multiple of the page)
    uint64_t block_list_bytes = 0;      // the lists of the free blocks of both pools
    uint64_t records_bytes = 0;         // the heap of the records of larger messages: their tables, bitmaps and states
    uint64_t large_bytes = 0;           // everything for larger messages: the two pools, their lists and the records' heap
    uint64_t slot_bytes = 0;            // the pool: slots and the list of free ones
    uint64_t region_bytes = 0;          // the region: everything above but engine_bytes
    uint64_t total_bytes = 0;           // region and engine_bytes: never above `limit`

    peer_layout peer;
};

// The distance between two blocks of larger messages: the block size, rounded up to 4096 when it is a multiple of it, else to
// 1024 when that is, else to a cache line. A block starts at a multiple of it (the areas of the pools are made page aligned).
uint64_t block_stride_of(uint64_t block_size);

// Throws std::invalid_argument, naming both sizes, when the limit cannot hold what the keys ask at the least.
// `cfg` has been validated (message size and reassembly bytes are resolved).
memory_plan plan_memory(const config& cfg);

} // namespace mdp
