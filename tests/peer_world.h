#pragma once

// The memory of an instance for tests that make peer records or the tables of one directly (without a context): the
// plan of a configuration, the region cut by it, the pool of message slots and the environment a record is made from.

#include "instance_memory.h"
#include "mdp/config.h"
#include "memory_plan.h"
#include "payload_memory.h"
#include "peer.h"

#include "mdp/messages.h"

#include <algorithm>
#include <memory>
#include <memory_resource>

struct peer_world
{
    // A small budget unless the configuration names one: the region is written at its start.
    static mdp::config small(mdp::config c)
    {
        if (c.memory_limit == mdp::config{}.memory_limit) {
            c.memory_limit = std::size_t{ 256 } << 20;
        }
        if (c.max_peers == mdp::config{}.max_peers) {
            c.max_peers = 4;
        }
        return c;
    }

    explicit peer_world(const mdp::config& c) :
        cfg(small(c)), plan(mdp::plan_memory(cfg)), mem(plan),
        slots(mem.slot_area, mem.slot_list, plan.slot_stride, plan.slots, plan.peers, plan.slots_guaranteed),
        env(mem.units, mem.nodes, mem.large, slots, mem.send_blocks, mem.reassembly_blocks, plan)
    {
    }

    mdp::config cfg;
    mdp::memory_plan plan;
    mdp::instance_memory mem;
    mdp::slot_pool slots;
    mdp::peer_environment env;
};

// A peer record made of such a world, which the record keeps until it is gone.
inline std::shared_ptr<mdp::mdp_peer> make_test_peer(const mdp::config& c, uint64_t incarnation = 1)
{
    auto world = std::make_shared<peer_world>(c);
    auto inner = std::allocate_shared<mdp::mdp_peer>(
        std::pmr::polymorphic_allocator<mdp::mdp_peer>(&world->env.nodes),
        0,
        mdp::resolve("127.0.0.1", "9"),
        world->cfg,
        std::make_shared<mdp::reassembly_budget>(world->cfg.max_reassembly_bytes, world->cfg.max_incomplete_messages),
        incarnation,
        nullptr,
        world->env);
    mdp::mdp_peer* raw = inner.get();
    return { raw, [inner = std::move(inner), world = std::move(world)](mdp::mdp_peer*) mutable {
                inner.reset();
                world.reset();
            } };
}
