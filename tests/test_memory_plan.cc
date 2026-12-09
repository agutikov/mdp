// The memory plan of a configuration (src/mdp/memory_plan.h): what the keys memory_limit and max_peers make of an
// instance, the examples of docs/memory.md, and the refusals of a limit that cannot hold the keys.
#include "check.h"

#include "instance_memory.h"
#include "mdp/config.h"
#include "mdp/context.h"
#include "memory_plan.h"
#include "payload_memory.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <memory>
#include <memory_resource>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

constexpr uint64_t mib = uint64_t{ 1 } << 20U;
constexpr uint64_t gib = uint64_t{ 1 } << 30U;

mdp::config with(uint64_t limit, size_t peers, const std::string& more = "")
{
    mdp::config c = mdp::config::from_string("memory_limit=" + std::to_string(limit) + "\nmax_peers=" + std::to_string(peers) +
                                             "\n" + more);
    return c;
}

void print(const char* name, const mdp::memory_plan& p)
{
    const auto n = [](uint64_t v) { return static_cast<unsigned long long>(v); };
    std::printf("%s\n", name);
    std::printf("  limit %llu, peers %llu, block_size %llu\n", n(p.limit), n(p.peers), n(p.block_size));
    std::printf("  span %llu, max_message_size %llu, reassembly %llu, send copies %llu\n",
                n(p.span),
                n(p.max_message_size),
                n(p.reassembly_bytes),
                n(p.send_copy_bytes));
    std::printf("  slots %llu stride %llu guaranteed %llu shared %llu bytes %llu\n",
                n(p.slots),
                n(p.slot_stride),
                n(p.slots_guaranteed),
                n(p.slots_shared),
                n(p.slot_bytes));
    std::printf("  delivery entries %llu chunks %llu ring %llu bytes %llu; events %llu entries %llu bytes\n",
                n(p.delivery_entries),
                n(p.delivery_chunks),
                n(p.delivery_ring_bytes),
                n(p.delivery_bytes),
                n(p.event_entries),
                n(p.event_bytes));
    std::printf("  peer unit %llu, peers %llu bytes; nodes %llu; larger messages %llu bytes\n",
                n(p.peer_unit_bytes),
                n(p.peers_bytes),
                n(p.node_bytes),
                n(p.large_bytes));
    std::printf("  blocks: stride %llu, send %llu (%llu bytes, %llu guaranteed a peer, largest send %llu), reassembly %llu "
                "(%llu bytes), "
                "lists %llu, records %llu\n",
                n(p.block_stride),
                n(p.send_blocks),
                n(p.send_area_bytes),
                n(p.send_blocks_guaranteed),
                n(p.max_send_message_size),
                n(p.reassembly_blocks),
                n(p.reassembly_area_bytes),
                n(p.block_list_bytes),
                n(p.records_bytes));
    std::printf("  unit: pending_ring %llu receiver_ring %llu actions %llu backlog %llu queues %llu completions %llu "
                "slot_lists %llu sender_room %llu states %llu nodes %llu histograms %llu\n",
                n(p.peer.pending_ring),
                n(p.peer.receiver_ring),
                n(p.peer.actions),
                n(p.peer.backlog),
                n(p.peer.queues),
                n(p.peer.completions),
                n(p.peer.slot_lists),
                n(p.peer.sender_room),
                n(p.peer.states),
                n(p.peer.nodes),
                n(p.peer.histograms));
    std::printf("  engine %llu, region %llu, total %llu\n", n(p.engine_bytes), n(p.region_bytes), n(p.total_bytes));
}

} // namespace

// The examples of docs/memory.md, pinned: a change of the derivation shows here and in the page together.
void examples_of_the_page()
{
    const mdp::memory_plan p = mdp::plan_memory(with(gib, 64));
    CHECK_EQ(p.span, 8192u);
    CHECK_EQ(p.max_message_size, 8'192'000u);
    CHECK_EQ(p.reassembly_bytes, 32'768'000u);
    CHECK_EQ(p.slot_stride, 1088u);
    CHECK_EQ(p.slots, 495'701u);
    CHECK_EQ(p.slots_guaranteed, 256u);
    CHECK_EQ(p.slots_shared, 479'317u);
    CHECK_EQ(p.peer_unit_bytes, 5'865'792u);
    CHECK_EQ(p.peers_bytes, 375'410'688u);
    CHECK_EQ(p.large_bytes, 112'361'472u);
    CHECK_EQ(p.send_blocks, 65'536u);
    CHECK_EQ(p.reassembly_blocks, 32'000u);
    CHECK_EQ(p.send_blocks_guaranteed, 512u);
    CHECK_EQ(p.records_bytes, 11'704'320u);
    CHECK_EQ(p.send_area_bytes + p.reassembly_area_bytes + p.block_list_bytes + p.records_bytes, p.large_bytes);
    CHECK_EQ(p.delivery_bytes, 18'022'400u);
    CHECK_EQ(p.event_bytes, 3'145'728u);
    CHECK_EQ(p.region_bytes, 1'052'770'304u);
    CHECK(p.total_bytes <= p.limit);

    const mdp::memory_plan few = mdp::plan_memory(with(gib, 8));
    CHECK_EQ(few.span, 131'072u);
    CHECK_EQ(few.peer_unit_bytes, 45'187'392u);
    CHECK_EQ(few.slots, 508'617u);

    const mdp::memory_plan big = mdp::plan_memory(with(24 * gib, 64));
    CHECK_EQ(big.span, 131'072u);
    CHECK_EQ(big.slots, 19'148'107u);
    CHECK_EQ(big.large_bytes, 1'848'803'328u);
    CHECK_EQ(big.send_copy_bytes, 1'610'612'736u);
    CHECK_EQ(big.region_bytes, 25'748'832'256u);
    CHECK(big.total_bytes <= big.limit);

    const mdp::memory_plan many = mdp::plan_memory(with(24 * gib, 1024));
    CHECK_EQ(many.span, 16'384u);
    CHECK_EQ(many.peer_unit_bytes, 8'487'232u);
    CHECK_EQ(many.slots, 13'853'284u);
}

// What every limit, count of peers and block size makes of the keys: a plan that is held to the limit, or a refusal that
// names the sizes; never a plan that is larger than the limit. More memory never gives a smaller window.
void every_plan_fits_or_is_refused()
{
    size_t made = 0, refused = 0;
    for (const size_t block : { size_t(1024), size_t(4096), size_t(8192) }) {
        for (const size_t peers : { size_t(1), size_t(2), size_t(8), size_t(64), size_t(1024) }) {
            uint64_t last_span = 0;
            for (const uint64_t limit :
                 { uint64_t(16) * mib, uint64_t(64) * mib, uint64_t(256) * mib, gib, 4 * gib, 24 * gib }) {
                try {
                    const mdp::memory_plan p =
                        mdp::plan_memory(with(limit, peers, "block_size=" + std::to_string(block) + "\n"));
                    made++;
                    CHECK(p.total_bytes <= limit);
                    CHECK(p.span >= 256 && (p.span & (p.span - 1)) == 0);
                    CHECK(p.span >= last_span);
                    CHECK(p.slots >= peers * p.slots_guaranteed);
                    CHECK(p.max_message_size >= block);
                    CHECK(p.region_bytes % (2 * mib) == 0);
                    last_span = p.span;
                } catch (const std::invalid_argument& e) {
                    refused++;
                    const std::string what = e.what();
                    CHECK(what.find("memory_limit") != std::string::npos);
                    CHECK(what.find("bytes") != std::string::npos);
                    CHECK_EQ(last_span, 0u); // a larger limit is refused only if a smaller one was
                }
            }
        }
    }
    std::printf("plans: %zu made, %zu refused\n", made, refused);
    CHECK(made > 0 && refused > 0);
}

// The region is cut as the plan counted: nothing runs out of it, for the limits that are cheap to write.
void the_region_holds_what_the_plan_counted()
{
    for (const size_t peers : { size_t(1), size_t(3), size_t(8) }) {
        const mdp::memory_plan p = mdp::plan_memory(with(256 * mib, peers));
        mdp::instance_memory mem(p);
        CHECK_EQ(mem.region.size(), p.region_bytes);
        CHECK_EQ(mem.units.count(), peers);
        std::vector<std::byte*> taken;
        for (size_t i = 0; i < peers; i++) {
            taken.push_back(mem.units.take());
            CHECK(taken.back() != nullptr);
        }
        CHECK(mem.units.take() == nullptr); // the part after the last is not there
        for (std::byte* unit : taken) {
            mem.units.give(unit);
        }
        CHECK_EQ(mem.units.in_use(), 0u);
    }
}

// The statistics say what the plan made, and what is in use never passes it; a context at the default limit.
void statistics_of_a_context()
{
    mdp::config c = mdp::config::from_string("log_level=off\n");
    c.listen = mdp::resolve("127.0.0.1", "0");
    mdp::context ctx(c);
    const mdp::stats s = ctx.stats_snapshot();
    const mdp::memory_plan p = mdp::plan_memory(with(gib, 64));
    CHECK_EQ(s.memory.limit_bytes, gib);
    CHECK_EQ(s.memory.region_bytes, p.region_bytes);
    CHECK_EQ(s.memory.peers_max, 64u);
    CHECK_EQ(s.memory.span, p.span);
    CHECK_EQ(s.memory.slots, p.slots);
    CHECK_EQ(s.memory.max_message_size, p.max_message_size);
    CHECK(s.memory.start_ns > 0);
    CHECK(s.memory.used_bytes <= s.memory.region_bytes);
    CHECK_EQ(s.memory.peers_in_use, 0u);
    CHECK_EQ(s.memory.slots_refused + s.memory.records_refused + s.memory.delivery_blocks_refused, 0u);
    std::printf("start: region %llu MiB written in %llu ms\n",
                static_cast<unsigned long long>(s.memory.region_bytes / mib),
                static_cast<unsigned long long>(s.memory.start_ns / 1'000'000));
}

// The limits that cannot hold what is asked are refused, naming the sizes.
void limits_that_cannot_hold_the_keys()
{
    const auto refusal = [](const mdp::config& c) {
        try {
            mdp::context ctx(c);
        } catch (const std::invalid_argument& e) {
            return std::string(e.what());
        }
        return std::string();
    };
    mdp::config small = with(8 * mib, 64);
    small.listen = mdp::resolve("127.0.0.1", "0");
    CHECK(refusal(small).find("memory_limit") != std::string::npos);
    mdp::config peers = with(256 * mib, 100000);
    CHECK(refusal(peers).find("max_peers") != std::string::npos);
    mdp::config ok = with(256 * mib, 4);
    ok.listen = mdp::resolve("127.0.0.1", "0");
    CHECK(refusal(ok).empty());
}

// The worked refusal of docs/memory.md for message slots: the pool of the default limit and 64 peers, drawn from by peers that
// each queue as many messages as max_enqueued_messages allows. The pool is the real one; its memory is not written.
void the_shared_slots_run_out_and_the_guarantee_stays()
{
    const mdp::memory_plan p = mdp::plan_memory(with(gib, 64));
    const mdp::config defaults;
    const size_t most = defaults.max_enqueued_messages;
    CHECK_EQ(most, 8192u);
    std::unique_ptr<std::byte[]> area(new std::byte[p.slots * p.slot_stride]); // untouched: the slots are not written
    std::vector<std::byte*> list(p.slots);
    mdp::slot_pool pool(area.get(), list.data(), p.slot_stride, p.slots, p.peers, p.slots_guaranteed);
    std::vector<std::unique_ptr<mdp::message_slots>> peers;
    const auto fill = [&](mdp::message_slots& s) {
        size_t got = 0;
        while (got < most && s.take() != nullptr) {
            got++;
        }
        return got;
    };
    const auto add_peer = [&] {
        peers.push_back(std::make_unique<mdp::message_slots>(pool, most, std::pmr::new_delete_resource()));
        return fill(*peers.back());
    };
    for (int i = 0; i < 60; i++) { // 60 peers get what they ask for: 8192 slots each
        CHECK_EQ(add_peer(), most);
    }
    CHECK_EQ(pool.used(), 60 * most);
    CHECK_EQ(pool.refusals(), 0u);
    const size_t last = add_peer(); // the 61st has its 256 and what the shared part still has
    std::printf("slots: 60 peers took %zu, the 61st %zu (of %llu), left in the pool %llu\n",
                60 * most,
                last,
                static_cast<unsigned long long>(p.slots),
                static_cast<unsigned long long>(p.slots - pool.used()));
    CHECK_EQ(last, 3'413u);
    const uint64_t refused_by_61 = pool.refusals();
    CHECK(refused_by_61 > 0);                                // the draw that found the shared part empty
    CHECK_EQ(p.slots - pool.used(), 3 * p.slots_guaranteed); // what is left is the guarantees of the other 3 peers
    CHECK_EQ(add_peer(), p.slots_guaranteed);                // the 62nd, which had nothing, still has its 256
    CHECK(pool.refusals() > refused_by_61);
    CHECK_EQ(p.slots - pool.used(), 2 * p.slots_guaranteed);
}

// The pools of blocks: a pool with no parts (reassembly) serves its blocks again and again, whole or not at all; one with parts
// (send) keeps each part's guarantee while the others hold the shared blocks, and takes nothing when it would fall short.
void the_block_pools_count_what_they_hand_out()
{
    constexpr size_t count = 64, stride = 1024;
    std::unique_ptr<std::byte[]> area(new std::byte[count * stride]);
    std::vector<std::byte*> list(count);
    mdp::block_pool one(area.get(), list.data(), stride, stride, count, 0, 0);
    std::vector<std::byte*> got(count);
    for (int round = 0; round < 10; round++) { // 10 times the pool's blocks, in pieces of 2: none is lost
        for (size_t at = 0; at < count; at += 2) {
            CHECK(one.take(&got[at], 2, 0));
        }
        CHECK_EQ(one.used(), count);
        CHECK(!one.take(got.data(), 1, 0));
        one.give(got.data(), count, 0);
        CHECK_EQ(one.used(), size_t{ 0 });
    }
    CHECK_EQ(one.refusals(), uint64_t{ 10 });

    std::vector<std::byte*> list2(count);
    mdp::block_pool parts(area.get(), list2.data(), stride, stride, count, 4, 4); // 4 guaranteed to each of 4, 48 shared
    std::vector<std::byte*> a(count), b(count), c(count), d(count);
    CHECK(parts.take(a.data(), 20, 0));       // 4 of its own and 16 shared
    CHECK(parts.take(b.data(), 30, 1));       // 4 of its own and 26 shared: 6 are left of them
    CHECK(!parts.take(b.data() + 30, 11, 1)); // 11 shared are needed: nothing is taken
    CHECK_EQ(parts.used(), size_t{ 50 });
    CHECK(parts.take(c.data(), 4, 2));  // part 2's guarantee, whatever the others hold
    CHECK(parts.take(d.data(), 10, 3)); // 4 of its own and the 6 shared that are left
    CHECK_EQ(parts.used(), count);
    CHECK(!parts.take(d.data() + 10, 1, 3));
    parts.give(a.data(), 20, 0); // 16 shared blocks are free again
    CHECK_EQ(parts.used(), size_t{ 44 });
    CHECK(parts.take(a.data(), 16, 3));
    CHECK(!parts.take(a.data() + 16, 1, 3));
    parts.give(a.data(), 16, 3);
    parts.give(d.data(), 10, 3);
    parts.give(c.data(), 4, 2);
    parts.give(b.data(), 30, 1);
    CHECK_EQ(parts.used(), size_t{ 0 });
    CHECK(parts.take(a.data(), 52, 0)); // its guarantee and all that is shared: the others' guarantees are kept
    CHECK(!parts.take(b.data(), 1, 0));
    CHECK(parts.take(b.data(), 4, 1));
}

// The worked refusal of docs/memory.md: at the default limit the send pool (65536 blocks of 1024 bytes) holds, for one peer,
// its guarantee of 512 blocks and what the 64 peers share (32768): 33280 blocks. Messages of the largest size (8000 blocks)
// are taken whole until a fifth has no room; the refused one takes nothing.
void the_pool_refuses_the_message_that_does_not_fit()
{
    mdp::config c = mdp::config::from_string("log_level=off\npacket_retransmission_timeout=20s\n");
    c.listen = mdp::resolve("127.0.0.1", "0");
    mdp::context a(c);
    mdp::context b(c); // not started: the messages stay with a
    const mdp::peer_id to_b = a.connect(b.local_endpoint());
    const size_t largest = static_cast<size_t>(a.stats_snapshot().memory.max_send_message_size);
    mdp::buffer message(largest);
    std::memset(message.data(), 3, message.size());
    size_t accepted = 0;
    mdp::send_status status = mdp::send_status::ok;
    while (accepted < 64) {
        status = a.send(to_b, message.cspan()).status;
        if (status != mdp::send_status::ok) {
            break;
        }
        accepted++;
    }
    const mdp::memory_stats m = a.stats_snapshot().memory;
    std::printf("the send pool of %llu blocks took %zu messages of %zu bytes (%llu blocks in use), then queue_full\n",
                static_cast<unsigned long long>(m.blocks_send),
                accepted,
                largest,
                static_cast<unsigned long long>(m.blocks_send_in_use));
    CHECK(status == mdp::send_status::queue_full);
    CHECK_EQ(largest, 8'192'000u);
    CHECK_EQ(m.blocks_send, 65'536u);
    CHECK_EQ(accepted, 4u);
    CHECK_EQ(m.blocks_send_in_use, 4u * 8000u);
    CHECK_EQ(m.blocks_send_refused, 1u);
    CHECK(a.send(to_b, message.cspan()).status == mdp::send_status::queue_full);
    CHECK_EQ(a.stats_snapshot().memory.blocks_send_in_use, m.blocks_send_in_use);
    CHECK_EQ(a.stats_snapshot().memory.blocks_send_refused, 2u);
    CHECK_EQ(a.stats_snapshot().counters.messages_refused_memory, 2u);
}

int main(int argc, char** argv)
{
    if (argc > 1 && std::strcmp(argv[1], "print") == 0) {
        print("1 GiB, 64 peers", mdp::plan_memory(with(gib, 64)));
        print("1 GiB, 8 peers", mdp::plan_memory(with(gib, 8)));
        print("24 GiB, 64 peers", mdp::plan_memory(with(24 * gib, 64)));
        print("24 GiB, 1024 peers", mdp::plan_memory(with(24 * gib, 1024)));
        try {
            print("1 GiB, 64 peers, 8 KiB blocks", mdp::plan_memory(with(gib, 64, "block_size=8192\n")));
        } catch (const std::exception& e) {
            std::printf("%s\n", e.what());
        }
        print("1 GiB, 4 peers, 8 KiB blocks", mdp::plan_memory(with(gib, 4, "block_size=8192\n")));
        return 0;
    }
    examples_of_the_page();
    every_plan_fits_or_is_refused();
    the_region_holds_what_the_plan_counted();
    statistics_of_a_context();
    limits_that_cannot_hold_the_keys();
    the_block_pools_count_what_they_hand_out();
    the_pool_refuses_the_message_that_does_not_fit();
    the_shared_slots_run_out_and_the_guarantee_stays();
    return CHECK_RESULT();
}
