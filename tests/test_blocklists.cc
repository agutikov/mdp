// Messages of several blocks as lists of blocks (mdp/batch.h, "Messages of several blocks"): the worked examples of the
// design computed (ids, blocks, the pool's counters, the bytes the library copied by kind), the refusals and their statuses,
// claims destroyed or committed short, views that outlive the context, and the reference (tests/oracle/oracle.h) held through
// every pair of calls under loss, duplication and reordering, and across restarts of the receiver. No timing is asserted.
#include "check.h"

#include "mdp/buffer.h"
#include "mdp/context.h"
#include "mdp/filter.h"
#include "oracle/oracle.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <memory>
#include <optional>
#include <ranges>
#include <span>
#include <string>
#include <thread>
#include <vector>

using namespace std::chrono_literals;

namespace {

mdp::config node(size_t block, const std::string& extra = "", uint16_t port = 0)
{
    std::string keys =
        std::string(block >= 8192 ? "memory_limit=512M" : (block >= 4096 ? "memory_limit=256M" : "memory_limit=128M")) +
        "\nmax_peers=4\nlog_level=off\npeer_heartbeat_delay=5ms\npacket_retransmission_timeout=20ms\n"
        "block_size=" +
        std::to_string(block) + "\n" + extra;
    mdp::config c = mdp::config::from_string(keys);
    c.listen = mdp::resolve("127.0.0.1", std::to_string(port));
    return c;
}

template<class F>
bool wait_for(F pred, std::chrono::milliseconds limit = 60s)
{
    const auto end = std::chrono::steady_clock::now() + limit;
    while (!pred()) {
        if (std::chrono::steady_clock::now() >= end) {
            return false;
        }
        std::this_thread::sleep_for(1ms);
    }
    return true;
}

uint16_t free_port()
{
    mdp::context probe(node(1024));
    return probe.local_endpoint().port();
}

struct pair
{
    explicit pair(size_t block, const std::string& keys = "") : a(node(block, keys)), b(node(block, keys))
    {
        a.start();
        b.start();
        to_b = a.connect(b.local_endpoint());
    }
    mdp::context a;
    mdp::context b;
    mdp::peer_id to_b = 0;
};

std::byte pattern(uint64_t id, size_t i)
{
    return static_cast<std::byte>((id * 31) + (i * 7) + (i >> 8));
}

void fill(std::span<const mdp::block_span> blocks, uint64_t id)
{
    size_t at = 0;
    for (const mdp::block_span& b : blocks) {
        for (size_t i = 0; i < b.size; i++) {
            b.data[i] = pattern(id, at++);
        }
    }
}

mdp::buffer bytes_of(uint64_t id, size_t n)
{
    mdp::buffer v(n);
    for (size_t i = 0; i < n; i++) {
        v.data()[i] = pattern(id, i);
    }
    return v;
}

bool view_holds(const mdp::received_view& v, uint64_t id, size_t n)
{
    if (v.size != n) {
        return false;
    }
    size_t at = 0;
    for (const mdp::block_view& b : v.blocks) {
        for (size_t i = 0; i < b.size; i++) {
            if (b.data[i] != pattern(id, at++)) {
                return false;
            }
        }
    }
    return at == n;
}

// The views of the next message, waiting for it.
std::vector<mdp::received_view> take_one(mdp::batch_receiver& r)
{
    std::vector<mdp::received_view> out;
    wait_for([&] {
        const auto views = r.take(1, 5ms);
        out.assign(views.begin(), views.end());
        return !out.empty();
    });
    return out;
}

bool ended_delivered(mdp::batch_sender& s, uint64_t id)
{
    std::array<mdp::completion, 8> out{};
    return wait_for([&] {
        const size_t n = s.completed(out, 5ms);
        for (size_t i = 0; i < n; i++) {
            if (out[i].first <= id && id < out[i].first + out[i].count) {
                return out[i].outcome == mdp::event_type::delivered;
            }
        }
        return false;
    });
}

// ---- the worked example: 64 KiB at 8 KiB blocks ----------------------------------------------------------------------------

void worked_64k_at_8k()
{
    pair p(8192);
    auto s = p.a.open_sender(p.to_b);
    auto r = p.b.open_receiver();
    mdp::claim_message_result c = s->claim_message(65536);
    CHECK(c.status == mdp::send_status::ok);
    CHECK(c.claim);
    CHECK_EQ(c.claim.size(), uint64_t{ 65536 });
    CHECK_EQ(c.claim.blocks().size(), size_t{ 8 });
    for (const mdp::block_span& b : c.claim.blocks()) {
        CHECK_EQ(b.size, 8192u);
        CHECK_EQ(reinterpret_cast<uintptr_t>(b.data) % 4096, uintptr_t{ 0 }); // a block is aligned to the page
    }
    CHECK_EQ(p.a.stats_snapshot().memory.blocks_send_in_use, uint64_t{ 8 });
    fill(c.claim.blocks(), 1);
    const mdp::commit_result done = s->commit_message(c.claim);
    CHECK(done.status == mdp::send_status::ok);
    CHECK_EQ(done.first, uint64_t{ 1 });
    CHECK_EQ(done.count, size_t{ 1 });
    CHECK(!c.claim); // committed: nothing is held
    CHECK(ended_delivered(*s, 1));
    // the blocks went back before completed() reported the message
    CHECK_EQ(p.a.stats_snapshot().memory.blocks_send_in_use, uint64_t{ 0 });

    const auto views = take_one(*r);
    CHECK_EQ(views.size(), size_t{ 1 });
    if (views.size() == 1) {
        const mdp::received_view& v = views[0];
        CHECK_EQ(v.id, uint64_t{ 1 });
        CHECK_EQ(v.size, uint64_t{ 65536 });
        CHECK(v.payload.empty());
        CHECK_EQ(v.blocks.size(), size_t{ 8 });
        CHECK(view_holds(v, 1, 65536));
        CHECK_EQ(p.b.stats_snapshot().memory.blocks_reassembly_in_use, uint64_t{ 8 });
        // The copies of the library, by kind: the placement alone, once.
        const mdp::stats sa = p.a.stats_snapshot();
        const mdp::stats sb = p.b.stats_snapshot();
        CHECK_EQ(sa.copies.in_bytes, uint64_t{ 0 });
        CHECK_EQ(sb.copies.placed_bytes, uint64_t{ 65536 });
        CHECK_EQ(sb.copies.out_bytes, uint64_t{ 0 });
        CHECK_EQ(sb.copies.linearized_bytes, uint64_t{ 0 });
        // linearize() is the one copy of this interface, into the application's memory, counted
        mdp::buffer small(65535);
        CHECK_EQ(mdp::linearize(v, small.span()), size_t{ 0 });
        mdp::buffer out(65536);
        CHECK_EQ(mdp::linearize(v, out.span()), size_t{ 65536 });
        CHECK(std::ranges::equal(out.cspan(), bytes_of(1, 65536).cspan()));
        CHECK_EQ(p.b.stats_snapshot().copies.linearized_bytes, uint64_t{ 65536 });
    }
    CHECK_EQ(r->release(1), size_t{ 1 });
    CHECK_EQ(p.b.stats_snapshot().memory.blocks_reassembly_in_use, uint64_t{ 0 });
    CHECK_EQ(r->held(), size_t{ 0 });
}

// ---- the old calls: the library's copies a message ------------------------------------------------------------------------

void old_calls_copy_in_and_out()
{
    pair p(4096);
    const mdp::buffer m = bytes_of(1, 1 << 20); // 1 MiB: 256 blocks
    CHECK(p.a.send(p.to_b, m.cspan()).status == mdp::send_status::ok);
    std::vector<mdp::received_message> got;
    CHECK(wait_for([&] { return p.b.receive(got, 1, 5ms) == 1; }));
    CHECK(got.size() == 1 && got[0].payload.size() == m.size() &&
          std::equal(m.data(), m.data() + m.size(), got[0].payload.data()));
    const mdp::stats sa = p.a.stats_snapshot();
    const mdp::stats sb = p.b.stats_snapshot();
    CHECK_EQ(sa.copies.in_bytes, uint64_t{ 1 << 20 });
    CHECK_EQ(sb.copies.placed_bytes, uint64_t{ 1 << 20 });
    CHECK_EQ(sb.copies.out_bytes, uint64_t{ 1 << 20 });
    CHECK(wait_for([&] { return p.a.stats_snapshot().memory.blocks_send_in_use == 0; }));
    CHECK_EQ(p.b.stats_snapshot().memory.blocks_reassembly_in_use, uint64_t{ 0 });

    // send() and take(): the view alone gives the out copy up
    CHECK(p.a.send(p.to_b, m.cspan()).status == mdp::send_status::ok);
    auto r = p.b.open_receiver();
    const auto views = take_one(*r);
    CHECK(views.size() == 1 && view_holds(views[0], 1, m.size()) && views[0].blocks.size() == 256);
    CHECK_EQ(p.b.stats_snapshot().copies.out_bytes, uint64_t{ 1 << 20 }); // the first message's, and no more
    r->release(1);

    // claim_message() and receive(): the sending side's copies are gone
    auto s = p.a.open_sender(p.to_b);
    auto c = s->claim_message(m.size());
    CHECK(c.status == mdp::send_status::ok);
    fill(c.claim.blocks(), 1);
    CHECK(s->commit_message(c.claim).count == 1);
    got.clear();
    CHECK(wait_for([&] { return p.b.receive(got, 1, 5ms) == 1; }));
    CHECK(got.size() == 1 && got[0].payload.size() == m.size() &&
          std::equal(m.data(), m.data() + m.size(), got[0].payload.data()));
    CHECK_EQ(p.a.stats_snapshot().copies.in_bytes, uint64_t{ 2u << 20 }); // the two send() calls only
}

// ---- refusals ---------------------------------------------------------------------------------------------------------------

void statuses_are_told_apart()
{
    pair p(8192);
    auto s = p.a.open_sender(p.to_b);
    const uint64_t largest = p.a.stats_snapshot().memory.max_send_message_size;
    CHECK(largest > 8192);
    CHECK(s->claim_message(0).status == mdp::send_status::empty_message);
    CHECK(s->claim_message(largest + 1).status == mdp::send_status::message_too_large);
    CHECK(p.a.send(p.to_b, mdp::buffer(largest + 1).cspan()).status == mdp::send_status::message_too_large);

    // 8 MiB of 8 KiB blocks is 1024; a peer is guaranteed an eighth of them and can hold what the others leave
    const uint64_t blocks = p.a.stats_snapshot().memory.blocks_send;
    const uint64_t guaranteed = blocks / (2 * 4);
    const uint64_t most = blocks - (3 * guaranteed);
    CHECK_EQ(largest, std::min<uint64_t>(p.a.stats_snapshot().memory.max_message_size, most * 8192));
    std::vector<mdp::message_claim> held;
    uint64_t taken = 0;
    while (taken + guaranteed <= most) {
        auto c = s->claim_message(guaranteed * 8192);
        CHECK(c.status == mdp::send_status::ok);
        if (c.status != mdp::send_status::ok) {
            break;
        }
        held.push_back(std::move(c.claim));
        taken += guaranteed;
    }
    CHECK_EQ(p.a.stats_snapshot().memory.blocks_send_in_use, taken);
    const uint64_t refused = p.a.stats_snapshot().memory.blocks_send_refused;
    const uint64_t counted = p.a.stats_snapshot().counters.messages_refused_memory;
    auto none = s->claim_message(guaranteed * 8192);
    CHECK(none.status == mdp::send_status::queue_full);
    CHECK(!none.claim);
    CHECK_EQ(p.a.stats_snapshot().memory.blocks_send_refused, refused + 1);
    CHECK_EQ(p.a.stats_snapshot().counters.messages_refused_memory, counted + 1);
    CHECK_EQ(p.a.stats_snapshot().memory.blocks_send_in_use, taken); // nothing kept from a draw that fell short
    // send() is refused alike, and a claim destroyed frees what it held
    CHECK(p.a.send(p.to_b, mdp::buffer(guaranteed * 8192).cspan()).status == mdp::send_status::queue_full);
    held.pop_back();
    CHECK_EQ(p.a.stats_snapshot().memory.blocks_send_in_use, taken - guaranteed);
    CHECK(s->claim_message(guaranteed * 8192).status == mdp::send_status::ok);
}

void a_claim_is_given_back_uncommitted_and_commits_short()
{
    pair p(4096);
    auto s = p.a.open_sender(p.to_b);
    auto r = p.b.open_receiver();
    {
        auto c = s->claim_message(40960);
        CHECK(c.status == mdp::send_status::ok);
        CHECK_EQ(p.a.stats_snapshot().memory.blocks_send_in_use, uint64_t{ 10 });
    }
    CHECK_EQ(p.a.stats_snapshot().memory.blocks_send_in_use, uint64_t{ 0 });
    // a claim never committed uses no id; a commit above the claim is refused and the claim stays held
    auto c = s->claim_message(40960);
    CHECK(c.status == mdp::send_status::ok);
    fill(c.claim.blocks(), 1);
    CHECK(s->commit_message(c.claim, 40961).status == mdp::send_status::message_too_large);
    CHECK(c.claim);
    // short: 10000 bytes need 3 of the 10 blocks, the others go back at once
    const mdp::commit_result done = s->commit_message(c.claim, 10000);
    CHECK_EQ(done.first, uint64_t{ 1 });
    CHECK(wait_for([&] { return p.a.stats_snapshot().memory.blocks_send_in_use <= 3; }));
    auto views = take_one(*r);
    CHECK(views.size() == 1 && views[0].size == 10000 && views[0].blocks.size() == 3 && view_holds(views[0], 1, 10000));
    r->release(1);
    // short enough for one datagram: it goes from a slot, the one copy of this interface, counted
    auto d = s->claim_message(40960);
    fill(d.claim.blocks(), 2);
    const uint64_t before = p.a.stats_snapshot().copies.in_bytes;
    CHECK_EQ(s->commit_message(d.claim, 3000).first, uint64_t{ 2 });
    CHECK_EQ(p.a.stats_snapshot().copies.in_bytes, before + 3000);
    views = take_one(*r);
    CHECK(views.size() == 1 && views[0].size == 3000 && views[0].payload.size() == 3000 && view_holds(views[0], 2, 3000));
    CHECK(views[0].blocks.size() == 1 && views[0].blocks[0].data == views[0].payload.data());
    r->release(1);
    CHECK(wait_for([&] { return p.a.stats_snapshot().memory.blocks_send_in_use == 0; }));
    // one datagram claimed this way is a slot, as claim() has it
    auto e = s->claim_message(100);
    CHECK(e.status == mdp::send_status::ok && e.claim.blocks().size() == 1 && e.claim.blocks()[0].size == 100);
    fill(e.claim.blocks(), 3);
    CHECK_EQ(s->commit_message(e.claim).first, uint64_t{ 3 });
    views = take_one(*r);
    CHECK(views.size() == 1 && view_holds(views[0], 3, 100) && views[0].payload.size() == 100);
}

void views_outlive_the_context()
{
    auto p = std::make_unique<pair>(4096);
    auto s = p->a.open_sender(p->to_b);
    auto r = p->b.open_receiver();
    auto c = s->claim_message(100000);
    fill(c.claim.blocks(), 1);
    CHECK(s->commit_message(c.claim).count == 1);
    auto views = take_one(*r);
    CHECK_EQ(views.size(), size_t{ 1 });
    const mdp::received_view v = views[0];
    CHECK(p->b.stop(2000ms, 5000ms));
    CHECK(view_holds(v, 1, 100000)); // stopped with the view held
    // a claim outliving the context keeps the memory it is in
    auto held = s->claim_message(50000);
    CHECK(held.status == mdp::send_status::ok);
    s.reset();
    p.reset();
    CHECK(view_holds(v, 1, 100000)); // the context is gone, the view's memory is kept by the receiver object
    r.reset();
}

// ---- the reference over every pair of calls
// -----------------------------------------------------------------------------------

enum class sends : uint8_t
{
    send,
    claim
};
enum class takes : uint8_t
{
    receive,
    take
};

size_t size_of_message(uint64_t id, size_t block)
{
    const std::array<size_t, 8> sizes{ 1, block - 1, block, block + 1, 2 * block, (64 * 1024) + 13, 5 * block, 300 * 1024 };
    return sizes[id % sizes.size()];
}

// Messages of the sizes around a block, under loss, duplication and reordering, through one pair of calls: the delivered set
// and its bytes are the reference's.
void the_reference_holds(size_t block, sends how_sent, takes how_taken)
{
    mdp::loss_filter_config loss;
    loss.seed = 5 + block + static_cast<uint64_t>(how_sent) * 3 + static_cast<uint64_t>(how_taken);
    loss.tx_drop = 0.04;
    loss.rx_drop = 0.02;
    loss.tx_duplicate = 0.02;
    mdp::loss_filter filter(loss);
    mdp::config ca = node(block, "max_enqueued_messages=64");
    ca.filter = filter.hook();
    mdp::context a(std::move(ca));
    mdp::context b(node(block));
    a.start();
    b.start();
    const mdp::peer_id to_b = a.connect(b.local_endpoint());
    auto s = a.open_sender(to_b);
    auto r = b.open_receiver();
    oracle::reliable_channel channel;
    constexpr uint64_t count = 48;
    std::atomic<bool> done{ false };
    std::thread taker([&] {
        std::vector<mdp::received_message> got;
        mdp::buffer linear;
        while (!done) {
            if (how_taken == takes::take) {
                const auto views = r->take(8, 2ms);
                for (const auto& v : views) {
                    if (linear.capacity() < v.size) {
                        linear = mdp::buffer(v.size);
                    }
                    linear.resize(v.size);
                    CHECK_EQ(mdp::linearize(v, linear.span()), static_cast<size_t>(v.size));
                    channel.received(0, v.id, linear.cspan());
                }
                r->release(views.size());
            } else {
                got.clear();
                b.receive(got, 8, 2ms);
                for (const auto& m : got) {
                    channel.received(0, m.id, m.payload.cspan());
                }
            }
        }
    });
    for (uint64_t id = 1; id <= count; id++) {
        const size_t n = size_of_message(id, block);
        const mdp::buffer m = bytes_of(id, n);
        channel.sent(0, id, m.cspan());
        for (;;) {
            if (how_sent == sends::send) {
                const mdp::sent_message sm = a.send(to_b, m.cspan());
                CHECK(sm.status == mdp::send_status::ok || sm.status == mdp::send_status::queue_full);
                if (sm.status == mdp::send_status::ok) {
                    CHECK_EQ(sm.id, id);
                    break;
                }
            } else {
                auto c = s->claim_message(n);
                CHECK(c.status == mdp::send_status::ok || c.status == mdp::send_status::queue_full);
                if (c.status == mdp::send_status::ok) {
                    fill(c.claim.blocks(), id);
                    const mdp::commit_result done_commit = s->commit_message(c.claim);
                    CHECK_EQ(done_commit.first, id);
                    break;
                }
            }
            std::this_thread::sleep_for(1ms);
        }
    }
    CHECK(wait_for([&] { return channel.received_count() == count; }));
    done = true;
    taker.join();
    const std::vector<std::string> problems = channel.verify(true);
    for (size_t i = 0; i < problems.size() && i < 10; i++) {
        std::fprintf(stderr, "%s\n", problems[i].c_str());
    }
    CHECK(problems.empty());
    CHECK(wait_for([&] { return a.stats_snapshot().memory.blocks_send_in_use == 0; }));
    r.reset();
    CHECK_EQ(b.stats_snapshot().memory.blocks_reassembly_in_use, uint64_t{ 0 });
}

// Restarts of the receiver in the middle of messages of many blocks: what arrives is what was sent, and the blocks of the
// messages that ended are back in the pools.
void the_reference_holds_across_restarts()
{
    mdp::loss_filter_config loss;
    loss.tx_drop = 0.03;
    loss.seed = 11;
    mdp::loss_filter filter(loss);
    mdp::config ca = node(1024, "max_enqueued_messages=32\nretransmission_retry_limit=6\nmax_backoff_doublings=1");
    ca.filter = filter.hook();
    mdp::context a(std::move(ca));
    a.start();
    const uint16_t port = free_port();
    const mdp::peer_id to_b = a.connect(mdp::resolve("127.0.0.1", std::to_string(port)));
    auto s = a.open_sender(to_b);
    oracle::reliable_channel channel;
    std::atomic<uint64_t> committed{ 0 };
    std::atomic<bool> stop_writing{ false };
    std::thread writer([&] {
        std::array<mdp::completion, 16> ends{};
        while (!stop_writing) {
            const uint64_t id = committed + 1;
            auto c = s->claim_message(200000 + (id % 7) * 1000);
            if (c.status == mdp::send_status::ok) {
                fill(c.claim.blocks(), id);
                const size_t n = static_cast<size_t>(c.claim.size());
                const mdp::commit_result done = s->commit_message(c.claim);
                if (done.count == 1) {
                    channel.sent(0, id, bytes_of(id, n).cspan());
                    committed = id;
                }
            }
            s->completed(ends, c.status == mdp::send_status::ok ? 0ms : 2ms);
        }
    });
    for (int run = 1; run <= 3; run++) {
        mdp::context b(node(1024, "", port));
        b.start();
        auto r = b.open_receiver();
        std::atomic<bool> taking{ true };
        std::thread taker([&] {
            mdp::buffer linear;
            while (taking) {
                const auto views = r->take(4, 2ms);
                for (const auto& v : views) {
                    if (linear.capacity() < v.size) {
                        linear = mdp::buffer(v.size);
                    }
                    linear.resize(v.size);
                    mdp::linearize(v, linear.span());
                    channel.received(0, v.id, linear.cspan());
                }
                r->release(views.size());
            }
        });
        const size_t before = channel.received_count();
        CHECK(wait_for([&] { return channel.received_count() >= before + 20; }));
        const bool stopped = b.stop(2'000ms, 20'000ms);
        CHECK(stopped || run == 3);
        taking = false;
        taker.join();
        CHECK_EQ(b.stats_snapshot().memory.blocks_reassembly_in_use, uint64_t{ 0 });
    }
    stop_writing = true;
    writer.join();
    // What was committed and did not arrive ended other than delivered: unknown to the reference.
    CHECK(a.stop(20'000ms, 0ms));
    for (uint64_t id = 1; id <= committed; id++) {
        if (a.message_state(to_b, id) != mdp::message_status::delivered) {
            channel.timed_out(0, id);
        }
    }
    const std::vector<std::string> problems = channel.verify(true);
    for (size_t i = 0; i < problems.size() && i < 10; i++) {
        std::fprintf(stderr, "%s\n", problems[i].c_str());
    }
    CHECK(problems.empty());
    CHECK_EQ(a.stats_snapshot().memory.blocks_send_in_use, uint64_t{ 0 });
}

} // namespace

int main()
{
    worked_64k_at_8k();
    old_calls_copy_in_and_out();
    statuses_are_told_apart();
    a_claim_is_given_back_uncommitted_and_commits_short();
    views_outlive_the_context();
    for (const size_t block : { size_t{ 1024 }, size_t{ 4096 } }) {
        for (const sends how_sent : { sends::send, sends::claim }) {
            for (const takes how_taken : { takes::receive, takes::take }) {
                the_reference_holds(block, how_sent, how_taken);
            }
        }
    }
    the_reference_holds_across_restarts();
    return CHECK_RESULT();
}
