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
        delivery_ring(cut.take(plan.delivery_ring_bytes), plan.delivery_ring_bytes),
        delivery_chunks(cut.take(plan.delivery_bytes - plan.delivery_ring_bytes)),
        event_ring(cut.take(plan.event_bytes), plan.event_bytes), node_arena(cut.take(plan.node_bytes), plan.node_bytes),
        nodes(node_arena, node_class_largest), units(cut.take(plan.peers_bytes), plan.peer_unit_bytes, plan.peers),
        large(cut.take(plan.large_bytes), plan.large_bytes), slot_area(cut.take(plan.slots * plan.slot_stride)),
        // The part of the region cut for the list of slots, which are pointers.
        // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast): the region is bytes
        slot_list(reinterpret_cast<std::byte**>(cut.take(plan.slots * sizeof(std::byte*))))
    {
    }

    // The largest block the context's node pool keeps in classes: a peer's record.
    static constexpr size_t node_class_largest = 4096;

    memory_region region;
    region_carver cut;
    bump_resource delivery_ring;
    std::byte* delivery_chunks;
    bump_resource event_ring;
    bump_resource node_arena;
    node_pool nodes; // peer records, control blocks and the nodes of the peer table
    unit_pool units; // the peers' parts
    large_heap large;
    std::byte* slot_area;
    std::byte** slot_list;
};

} // namespace mdp
