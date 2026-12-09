#pragma once

// The region of an instance cut into the parts the plan counted (memory_plan.h), and the resources made of them.

#include "memory.h"
#include "memory_plan.h"

#include <cstddef>
#include <memory_resource>

namespace mdp {

class instance_memory
{
public:
    explicit instance_memory(const memory_plan& plan) :
        region(plan.region_bytes), cut(region.data(), region.size()),
        // The areas of the blocks first: the region starts on a page and so does each area, so that a block is aligned to its
        // stride (memory_plan.h, block_stride_of).
        send_area(cut.take(plan.send_area_bytes)), reassembly_area(cut.take(plan.reassembly_area_bytes)),
        send_blocks(send_area,
                    cut.take_pointers(plan.send_blocks),
                    plan.block_stride,
                    plan.block_size,
                    plan.send_blocks,
                    plan.peers,
                    plan.send_blocks_guaranteed),
        reassembly_blocks(reassembly_area,
                          cut.take_pointers(plan.reassembly_blocks),
                          plan.block_stride,
                          plan.block_size,
                          plan.reassembly_blocks,
                          0,
                          0),
        delivery_ring(cut.take(plan.delivery_ring_bytes), plan.delivery_ring_bytes),
        delivery_chunks(cut.take(plan.delivery_bytes - plan.delivery_ring_bytes)),
        event_ring(cut.take(plan.event_bytes), plan.event_bytes), node_arena(cut.take(plan.node_bytes), plan.node_bytes),
        nodes(node_arena, node_class_largest), units(cut.take(plan.peers_bytes), plan.peer_unit_bytes, plan.peers),
        large(cut.take(plan.records_bytes), plan.records_bytes), slot_area(cut.take(plan.slots * plan.slot_stride)),
        // The part of the region cut for the list of slots, which are pointers.
        slot_list(cut.take_pointers(plan.slots))
    {
    }

    // The largest block the context's node pool keeps in classes: a peer's record.
    static constexpr size_t node_class_largest = 4096;

    memory_region region;
    region_carver cut;
    std::byte* send_area;
    std::byte* reassembly_area;
    block_pool send_blocks;       // the blocks of the larger messages to send: claimed by the application, read by the engine
    block_pool reassembly_blocks; // the blocks of the larger messages received: placed by the engine, read by the application
    bump_resource delivery_ring;
    std::byte* delivery_chunks;
    bump_resource event_ring;
    bump_resource node_arena;
    node_pool nodes;  // peer records, control blocks and the nodes of the peer table
    unit_pool units;  // the peers' parts
    large_heap large; // the records of larger messages: their tables, bitmaps and states
    std::byte* slot_area;
    std::byte** slot_list;
};

} // namespace mdp
