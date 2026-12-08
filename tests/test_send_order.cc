// The order in which the sender hands out the datagrams of one peer in a round: small messages between the blocks
// of a large one. The peer record is driven directly, a round at a time, with the time as an argument.
//
// Notation of the rounds: `sN` a message of one datagram with id N, `LN.bK` block K of the larger message N, a
// trailing ' a block sent again. The rounds are those of the worked examples of the design of the rule: a round of
// 8 datagrams, the blocks keep 4 of them while a queued message waits (the share 50 %); a share of the whole round
// is the order of before (every block of the started messages first).
#include "check.h"

#include "mdp/config.h"
#include "mdp/context.h"
#include "peer.h"
#include "wire.h"

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <thread>
#include <vector>

using namespace std::chrono_literals;

namespace {

constexpr size_t block = 1024;
constexpr size_t round_room = 8;
constexpr size_t half = 4;  // the blocks' share of the round at 50 %
constexpr size_t whole = 8; // the whole round: blocks first
constexpr size_t span = 65536;

const mdp::time_point t0 = std::chrono::steady_clock::now();

struct fixture
{
    mdp::config cfg;
    std::shared_ptr<mdp::mdp_peer> peer;
    std::chrono::milliseconds clock{ 0 };

    // `retransmit_after`: the time a datagram waits for its confirmation before it is sent again
    explicit fixture(std::chrono::milliseconds retransmit_after = 200ms)
    {
        cfg.block_size = block;
        cfg.packet_retransmission_timeout = retransmit_after;
        peer = std::make_shared<mdp::mdp_peer>(
            0,
            mdp::resolve("127.0.0.1", "9"),
            cfg,
            std::make_shared<mdp::reassembly_budget>(cfg.max_reassembly_bytes, cfg.max_incomplete_messages),
            1,
            nullptr);
        peer->established = true;
    }

    // A message of `blocks` blocks (1: one datagram); returns its id.
    mdp::msg_id queue(size_t blocks)
    {
        mdp::msg_id id = 0;
        CHECK(peer->enqueue(std::make_shared<const mdp::buffer>(blocks * block), 1000, 1000, id) ==
              mdp::mdp_peer::enqueue_result::ok);
        return id;
    }
    void queue_singles(size_t n)
    {
        for (size_t i = 0; i < n; i++) {
            queue(1);
        }
    }

    // One round at `at` ms after the start; the datagrams it hands out, in order.
    std::vector<std::string> round(std::chrono::milliseconds at, size_t reserve, size_t room = round_room)
    {
        clock = at;
        std::vector<mdp::mdp_peer::tx_item> items;
        std::vector<mdp::sender_window::event> events;
        peer->collect_tx(t0 + at,
                         { .room = room,
                           .block_reserve = reserve,
                           .block_share_percent = reserve * 100 / room,
                           .max_span = span,
                           .max_in_flight = cfg.max_datagrams_in_flight },
                         items,
                         events);
        CHECK(events.empty());
        std::vector<std::string> out;
        for (const auto& it : items) {
            std::string s =
                it.multipart ? "L" + std::to_string(it.id) + ".b" + std::to_string(it.block) : "s" + std::to_string(it.id);
            out.push_back(s + (it.retransmission ? "'" : ""));
        }
        return out;
    }

    // The peer confirmed the blocks of message `id` listed in `have`.
    void confirm_blocks(mdp::msg_id id, const std::set<uint32_t>& have)
    {
        const uint32_t count = peer->swin.block_count(id);
        mdp::buffer bits(mdp::wire::window_bytes(count));
        std::ranges::fill(bits.span(), std::byte{ 0 });
        for (const uint32_t b : have) {
            bits.span()[b / 8] |= static_cast<std::byte>(1U << (b % 8));
        }
        peer->swin.on_block_entry(id, bits.cspan(), t0 + clock);
    }
};

using rows = std::vector<std::string>;

rows range(const std::string& message, uint32_t from, uint32_t to)
{
    rows r;
    for (uint32_t b = from; b <= to; b++) {
        r.push_back(message + ".b" + std::to_string(b));
    }
    return r;
}

rows join(std::initializer_list<rows> parts)
{
    rows r;
    for (const auto& p : parts) {
        r.insert(r.end(), p.begin(), p.end());
    }
    return r;
}

// Example 1: a message of 20 blocks queued first, six messages of one datagram after round 1.
void small_messages_between_the_blocks()
{
    for (const bool shared : { false, true }) {
        const size_t reserve = shared ? half : whole;
        fixture f;
        CHECK_EQ(f.queue(20), mdp::msg_id{ 1 });
        CHECK(f.round(0ms, reserve) == range("L1", 0, 7));
        f.queue_singles(6); // ids 2 to 7
        if (shared) {
            CHECK(f.round(1ms, reserve) == join({ { "s2", "s3", "s4", "s5" }, range("L1", 8, 11) }));
            CHECK(f.round(2ms, reserve) == join({ { "s6", "s7" }, range("L1", 12, 17) }));
            CHECK(f.round(3ms, reserve) == range("L1", 18, 19));
        } else {
            CHECK(f.round(1ms, reserve) == range("L1", 8, 15));
            CHECK(f.round(2ms, reserve) == join({ range("L1", 16, 19), { "s2", "s3", "s4", "s5" } }));
            CHECK(f.round(3ms, reserve) == rows({ "s6", "s7" }));
        }
        CHECK(f.round(4ms, reserve).empty());
    }
}

// Example 2: the same, with block 5 lost: the retransmission goes first in a round, in both orders.
void a_loss_in_a_block_of_the_large_message()
{
    for (const bool shared : { false, true }) {
        const size_t reserve = shared ? half : whole;
        fixture f;
        f.queue(20);
        f.round(0ms, reserve);
        f.queue_singles(4); // ids 2 to 5
        f.round(1ms, reserve);
        f.queue_singles(4); // ids 6 to 9
        f.round(2ms, reserve);
        f.queue_singles(4); // ids 10 to 13
        std::set<uint32_t> have;
        for (uint32_t b = 0; b < (shared ? 16U : 20U); b++) {
            have.insert(b);
        }
        have.erase(5); // lost
        f.confirm_blocks(1, have);
        const auto r = f.round(200ms, reserve); // block 5 is due again (200 ms after its first transmission)
        if (shared) {
            CHECK(r == join({ { "L1.b5'", "s10", "s11", "s12" }, range("L1", 16, 19) }));
            CHECK(f.round(200ms, reserve) == rows({ "s13" }));
        } else {
            CHECK(r == rows({ "L1.b5'", "s6", "s7", "s8", "s9", "s10", "s11", "s12" }));
            CHECK(f.round(200ms, reserve) == rows({ "s13" }));
        }
    }
}

// Example 3, the bound: while messages of one datagram wait, the blocks get their share of every round.
void the_large_message_is_not_starved()
{
    fixture f;
    f.queue(20);
    f.round(0ms, half);
    f.queue_singles(40); // ids 2 to 41
    size_t blocks_sent = 0;
    size_t rounds = 0;
    mdp::msg_id next_small = 2;
    while (blocks_sent < 12) {
        const auto r = f.round(std::chrono::milliseconds(++rounds), half);
        const size_t b = static_cast<size_t>(std::ranges::count_if(r, [](const std::string& s) { return s[0] == 'L'; }));
        CHECK(b >= half); // never fewer blocks than their share while smalls wait
        blocks_sent += b;
        // the smalls go in the order of their ids
        for (const auto& s : r) {
            if (s[0] == 's') {
                CHECK_EQ(s, "s" + std::to_string(next_small++));
            }
        }
        f.queue_singles(4);
        CHECK(rounds < 10);
    }
    CHECK_EQ(rounds, 3u); // 12 blocks of 20 are left after round 0, 4 a round
    // The smalls queued behind went on in full rounds once the blocks were out.
    const auto r = f.round(std::chrono::milliseconds(10), half);
    CHECK(r == rows({ "s14", "s15", "s16", "s17", "s18", "s19", "s20", "s21" }));
}

// Example 4: a larger message behind a larger one is started so that the small one after it can pass the blocks.
void a_small_message_passes_two_large_ones()
{
    for (const bool shared : { false, true }) {
        const size_t reserve = shared ? half : whole;
        fixture f;
        CHECK_EQ(f.queue(12), mdp::msg_id{ 1 });
        CHECK(f.round(0ms, reserve) == range("L1", 0, 7));
        CHECK_EQ(f.queue(6), mdp::msg_id{ 2 });
        CHECK_EQ(f.queue(1), mdp::msg_id{ 3 });
        if (shared) {
            CHECK(f.round(1ms, reserve) == join({ { "s3" }, range("L1", 8, 11), range("L2", 0, 2) }));
            CHECK(f.round(2ms, reserve) == range("L2", 3, 5));
        } else {
            CHECK(f.round(1ms, reserve) == join({ range("L1", 8, 11), range("L2", 0, 3) }));
            CHECK(f.round(2ms, reserve) == join({ range("L2", 4, 5), { "s3" } }));
        }
    }
}

// The messages of one datagram do not start a larger message early when none waits behind it.
void larger_messages_start_in_order_when_no_small_one_waits()
{
    fixture f;
    f.queue(12);
    f.queue(12);
    CHECK(f.round(0ms, half) == range("L1", 0, 7));
    CHECK(f.round(1ms, half) == join({ range("L1", 8, 11), range("L2", 0, 3) })); // L2 starts when L1's blocks are out
    CHECK_EQ(f.peer->swin.pending(), 2u);
}

// Any mix of sizes, any share: the same messages go out, every block once, the ids start in order and the
// blocks of a message go in order. (Nothing is lost or repeated by the schedule; only the times change.)
void every_schedule_sends_the_same_datagrams()
{
    uint64_t state = 12345;
    const auto next = [&state](uint64_t n) {
        state = state * 6364136223846793005ULL + 1442695040888963407ULL;
        return (state >> 33U) % n;
    };
    for (int trial = 0; trial < 200; trial++) {
        const size_t reserve = 1 + next(round_room);
        fixture f(24h);
        std::map<mdp::msg_id, size_t> blocks_of;
        std::map<std::string, int> seen;
        std::map<mdp::msg_id, uint32_t> next_block;
        for (int r = 0; r < 60; r++) {
            const size_t arrivals = next(4);
            for (size_t i = 0; i < arrivals; i++) {
                const size_t blocks = next(5) == 0 ? 2 + next(30) : 1;
                blocks_of[f.queue(blocks)] = blocks;
            }
            for (const auto& s : f.round(std::chrono::milliseconds(r), reserve)) {
                seen[s]++;
                const mdp::msg_id id = std::stoull(s.substr(1));
                if (s[0] == 'L') {
                    const auto b = static_cast<uint32_t>(std::stoul(s.substr(s.find('b') + 1)));
                    CHECK_EQ(b, next_block[id]++); // the blocks of a message go in order
                }
                CHECK(blocks_of.contains(id));
            }
        }
        // Run on until every queue is empty, then compare with what was queued.
        for (int r = 60; r < 400; r++) {
            for (const auto& s : f.round(std::chrono::milliseconds(r), reserve)) {
                seen[s]++;
                if (s[0] == 'L') {
                    const mdp::msg_id id = std::stoull(s.substr(1));
                    const auto b = static_cast<uint32_t>(std::stoul(s.substr(s.find('b') + 1)));
                    CHECK_EQ(b, next_block[id]++);
                }
            }
        }
        size_t expected = 0;
        for (const auto& [id, blocks] : blocks_of) {
            expected += blocks;
            if (blocks == 1) {
                CHECK_EQ(seen["s" + std::to_string(id)], 1);
            } else {
                for (uint32_t b = 0; b < blocks; b++) {
                    CHECK_EQ(seen["L" + std::to_string(id) + ".b" + std::to_string(b)], 1);
                }
            }
        }
        size_t total = 0;
        for (const auto& [name, n] : seen) {
            total += static_cast<size_t>(n);
        }
        CHECK_EQ(total, expected);
        CHECK(f.peer->out_queue.empty());
        CHECK_EQ(f.peer->queued_single, 0u);
        CHECK_EQ(f.peer->swin.anomalies(), 0u); // the ids were started in increasing order
    }
}

// Two instances over loopback: a message of one datagram sent after a 32 MiB one is delivered while the large one is
// still on its way (it is not asked how long that takes: the large message needs thousands of rounds, the small one
// two), and both arrive whole.
void a_small_message_is_delivered_before_the_large_one_before_it()
{
    constexpr size_t large = size_t{ 32 } << 20U;
    constexpr size_t small = 4096;
    const std::string keys = "block_size=4096\nmax_message_size=" + std::to_string(large) +
                             "\nmax_reassembly_bytes=" + std::to_string(large * 4) + "\nlog_level=error\n";
    mdp::config cfg = mdp::config::from_string(keys);
    cfg.listen = mdp::resolve("127.0.0.1", "0");
    mdp::context a(cfg);
    mdp::context b(cfg);
    a.start();
    b.start();
    const mdp::peer_id pb = a.connect(b.local_endpoint());
    mdp::buffer big(large);
    std::ranges::fill(big.span(), std::byte{ 7 });
    mdp::buffer little(small);
    std::ranges::fill(little.span(), std::byte{ 9 });
    const auto first = a.send(pb, big.cspan());
    const auto second = a.send(pb, little.cspan());
    CHECK(first.status == mdp::send_status::ok && second.status == mdp::send_status::ok);
    const auto until = std::chrono::steady_clock::now() + 60s;
    while (a.message_state(pb, second.id) != mdp::message_status::delivered && std::chrono::steady_clock::now() < until) {
        std::this_thread::sleep_for(100us);
    }
    CHECK(a.message_state(pb, second.id) == mdp::message_status::delivered);
    CHECK(a.message_state(pb, first.id) != mdp::message_status::delivered);
    while (a.message_state(pb, first.id) != mdp::message_status::delivered && std::chrono::steady_clock::now() < until) {
        std::this_thread::sleep_for(1ms);
    }
    CHECK(a.message_state(pb, first.id) == mdp::message_status::delivered);
    std::vector<mdp::received_message> in;
    while (in.size() < 2 && std::chrono::steady_clock::now() < until) {
        b.receive(in, 2, 50ms);
    }
    CHECK_EQ(in.size(), 2u);
    for (const auto& m : in) {
        CHECK_EQ(m.payload.size(), m.id == first.id ? large : small);
        CHECK(std::ranges::all_of(m.payload.cspan(),
                                  [&](std::byte x) { return x == (m.id == first.id ? std::byte{ 7 } : std::byte{ 9 }); }));
    }
    a.stop();
    b.stop();
}

} // namespace

int main()
{
    a_small_message_is_delivered_before_the_large_one_before_it();
    small_messages_between_the_blocks();
    a_loss_in_a_block_of_the_large_message();
    the_large_message_is_not_starved();
    a_small_message_passes_two_large_ones();
    larger_messages_start_in_order_when_no_small_one_waits();
    every_schedule_sends_the_same_datagrams();
    return CHECK_RESULT();
}
