// Messages larger than one datagram, on the pure pieces: block arithmetic, the
// wire forms of a block and of a blocks entry (fixed byte vectors, malformed
// forms), reassembly in receiver_window (every arrival order, limits, expiry,
// reports) and the selective retransmission of sender_window.
#include "check.h"

#include "blocks.h"
#include "raw_packets.h"
#include "receiver_window.h"
#include "sender_window.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <map>
#include <numeric>
#include <random>
#include <set>

using namespace mdp;
using ms = std::chrono::milliseconds;
using bv = receiver_window::block_verdict;
using ev = sender_window::event_kind;

static time_point T(int64_t t)
{
    return time_point{} + ms(t);
}

static mdp::buffer hex(const std::string& s)
{
    mdp::buffer b(s.size() / 2);
    for (size_t i = 0; i < b.size(); i++) {
        b.data()[i] = static_cast<std::byte>(std::stoi(s.substr(2 * i, 2), nullptr, 16));
    }
    return b;
}

static bool same(std::span<const std::byte> a, std::span<const std::byte> b)
{
    return a.size() == b.size() && (a.empty() || std::memcmp(a.data(), b.data(), a.size()) == 0);
}

// ---- arithmetic ---------------------------------------------------------------

static void arithmetic()
{
    constexpr uint64_t p = 1452;
    CHECK_EQ(blocks::payload_size(1472), p);
    CHECK_EQ(blocks::payload_size(576), 556u);
    CHECK_EQ(blocks::payload_size(9000), 8980u);
    const uint64_t sizes[] = { 0, 1, p - 1, p, p + 1, 2 * p, 2 * p + 1, 7 * p, 7 * p - 1, 7 * p + 1 };
    const uint64_t counts[] = { 0, 1, 1, 1, 2, 2, 3, 7, 7, 8 };
    for (size_t i = 0; i < std::size(sizes); i++) {
        CHECK_EQ(blocks::block_count(sizes[i], p), counts[i]);
        CHECK_EQ(blocks::is_multipart(sizes[i], p), sizes[i] > p);
    }
    CHECK_EQ(blocks::block_count(0xFFFFFFFFull, p), 2957967u);
    // the rows of the computed tables
    CHECK_EQ(blocks::block_count(4u << 20, 1480), 2834u);
    CHECK_EQ(blocks::block_count(4u << 20, 556), 7544u);
    CHECK_EQ(blocks::block_count(4u << 20, 1452), 2889u);
    CHECK_EQ(blocks::block_count(4u << 20, 8980), 468u);
    CHECK_EQ(blocks::block_count(64u << 20, 556), 120700u);
    CHECK_EQ(blocks::block_length(4u << 20, 1480, 2833), 1464u);
    CHECK_EQ(wire::window_bytes(2834), 360u);
    CHECK_EQ(wire::window_bytes(1), 8u);
    CHECK_EQ(wire::window_bytes(64), 8u);
    CHECK_EQ(wire::window_bytes(65), 16u);
    // the blocks of a message tile it exactly, for every small size and payload
    for (uint64_t pp = 1; pp <= 9; pp++) {
        for (uint64_t n = 1; n <= 60; n++) {
            uint64_t c = blocks::block_count(n, pp);
            uint64_t sum = 0;
            for (uint64_t b = 0; b < c; b++) {
                CHECK_EQ(blocks::block_offset(b, pp), sum);
                uint64_t len = blocks::block_length(n, pp, b);
                CHECK(len >= 1 && len <= pp);
                sum += len;
            }
            CHECK_EQ(sum, n);
            CHECK_EQ(blocks::block_length(n, pp, c), 0u);
        }
    }
    // the largest block count the limits allow: 64 MiB at the smallest datagram
    CHECK_EQ(blocks::block_count(64u << 20, 64 - wire::header_size), 1525202u);
}

// ---- wire -----------------------------------------------------------------------

static wire::malformed_reason why(const mdp::buffer& b, bool truncated = false)
{
    auto p = wire::parse(b.cspan(), truncated, true);
    return p.cls == wire::pkt_class::malformed ? p.why : wire::malformed_reason::none;
}

static void wire_forms()
{
    using wire::malformed_reason;
    // A block: id 5, a message of 10 bytes in blocks of 4, block 2 (computed with python's zlib).
    mdp::buffer v = hex("20000000000000050000000a000000022b2eb36661626364");
    auto p = wire::parse(v.cspan(), false, true);
    CHECK(p.cls == wire::pkt_class::data);
    CHECK_EQ(p.h.flags, wire::flag_multipart);
    CHECK_EQ(p.h.id, 5u);
    CHECK_EQ(p.h.size, 10u); // the whole message
    CHECK_EQ(p.h.block, 2u);
    CHECK_EQ(p.payload.size(), 4u);
    CHECK(same(raw::block_datagram(5, 10, 2, raw::filled(4, 0).cspan()).cspan().first(16), v.cspan().first(16)));

    // A confirmation with a blocks entry (id 7: blocks 0..3, bits 0,1,3) and a received entry (9).
    mdp::buffer c = hex("8100000000000000000000280000000066449e790000000000000003200000000000000700000000000000040b000000000000"
                        "004000000000000009");
    p = wire::parse(c.cspan(), false, true);
    CHECK(p.cls == wire::pkt_class::confirmation);
    CHECK_EQ(p.entry_count(), 2u);
    size_t seen = 0;
    p.for_each_entry([&](const wire::entry_view& e) {
        if (seen++ == 0) {
            CHECK_EQ(e.type, wire::entry_blocks);
            CHECK_EQ(e.id, 7u);
            CHECK_EQ(e.first, 0u);
            CHECK_EQ(e.count, 4u);
            CHECK_EQ(e.bits.size(), 8u);
            CHECK(blocks::bit_get(e.bits, 0) && blocks::bit_get(e.bits, 1) && !blocks::bit_get(e.bits, 2) &&
                  blocks::bit_get(e.bits, 3));
        } else {
            CHECK_EQ(e.type, wire::entry_received);
            CHECK_EQ(e.id, 9u);
        }
    });
    // and the encoder produces the same bytes
    {
        mdp::buffer bits(8);
        std::memset(bits.data(), 0, 8);
        bits.data()[0] = std::byte{ 0x0B };
        std::vector<uint64_t> words;
        wire::append_blocks_entry(words, 7, 0, 4, bits.cspan());
        words.push_back(raw::received(9));
        mdp::buffer payload(8 * (1 + words.size()));
        wire::encode_confirmation(payload.span(), 3, words);
        CHECK(same(raw::datagram(0x81, 0, payload.cspan()).cspan(), c.cspan()));
    }

    // a window round trip for odd sizes
    for (uint32_t count : { 1u, 7u, 8u, 63u, 64u, 65u, 200u }) {
        mdp::buffer bits(wire::window_bytes(count));
        std::memset(bits.data(), 0, bits.size());
        for (uint32_t i = 0; i < count; i += 3) {
            blocks::bit_set(bits.span(), i);
        }
        std::vector<uint64_t> words;
        wire::append_blocks_entry(words, 9, 128, count, bits.cspan());
        CHECK_EQ(words.size(), 2 + bits.size() / 8);
        mdp::buffer payload(8 * (1 + words.size()));
        wire::encode_confirmation(payload.span(), 0, words);
        mdp::buffer dg = raw::datagram(0x81, 0, payload.cspan());
        auto q = wire::parse(dg.cspan(), false, true);
        CHECK(q.cls == wire::pkt_class::confirmation);
        q.for_each_entry([&](const wire::entry_view& e) {
            CHECK_EQ(e.first, 128u);
            CHECK_EQ(e.count, count);
            CHECK(same(e.bits, bits.cspan()));
        });
    }

    // malformed blocks: counted as `block`, never read past the datagram
    auto blk = [](uint32_t total, uint32_t block, size_t payload) {
        return raw::block_datagram(1, total, block, raw::filled(payload, 1).cspan());
    };
    CHECK(why(blk(10, 2, 4)) == malformed_reason::none);
    CHECK(why(blk(10, 3, 4)) == malformed_reason::block); // 3 blocks: 0..2
    CHECK(why(blk(10, 0xFFFFFFFFu, 4)) == malformed_reason::block);
    CHECK(why(blk(10, 0, 0)) == malformed_reason::block); // an empty block
    CHECK(why(blk(4, 0, 4)) == malformed_reason::block);  // the message fits one datagram
    CHECK(why(blk(3, 0, 4)) == malformed_reason::block);
    CHECK(why(blk(5, 1, 4)) == malformed_reason::none); // 2 blocks
    CHECK(why(blk(5, 2, 4)) == malformed_reason::block);
    CHECK(why(blk(10, 2, 4), true) == malformed_reason::size_exceeds_datagram); // the kernel cut it
    {
        mdp::buffer d = blk(10, 2, 4);
        d.data()[22] ^= std::byte{ 1 };
        CHECK(why(d) == malformed_reason::checksum);
    }
    CHECK(why(raw::datagram(0x30, 1, raw::filled(4, 1).cspan())) == malformed_reason::flags);
    CHECK(why(raw::datagram(0x20, 0, raw::filled(4, 1).cspan(), 10, true, 0)) == malformed_reason::id);
    CHECK(why(raw::datagram(0, 1, raw::filled(4, 1).cspan(), -1, true, 1)) ==
          malformed_reason::flags); // block field on a single packet

    // malformed blocks entries
    auto entry = [](std::vector<uint64_t> words) {
        mdp::buffer payload(8 * (1 + words.size()));
        wire::encode_confirmation(payload.span(), 0, words);
        return raw::datagram(0x81, 0, payload.cspan());
    };
    const uint64_t head = wire::make_entry(wire::entry_blocks, 5);
    CHECK(why(entry({ head, (0ull << 32) | 4, 0x0Bull << 56 })) == malformed_reason::none);
    CHECK(why(entry({ head, (0ull << 32) | 0, 0 })) == malformed_reason::block);             // no blocks
    CHECK(why(entry({ head })) == malformed_reason::block);                                  // cut after word 0
    CHECK(why(entry({ head, (0ull << 32) | 65, 0xFF })) == malformed_reason::block);         // bitmap beyond the datagram
    CHECK(why(entry({ head, (0ull << 32) | 4, 0x1Bull << 56 })) == malformed_reason::block); // a bit beyond `count`
    CHECK(why(entry({ head, (0ull << 32) | 64, 0xFFull })) == malformed_reason::none);
    CHECK(why(entry({ wire::make_entry(wire::entry_blocks, 0), 4, 1 })) == malformed_reason::id);
    CHECK(why(entry({ head, 4, 1ull << 56, raw::received(3) })) == malformed_reason::none); // entries follow
    CHECK(why(entry({ head, 4, 1ull << 56, 77 })) == malformed_reason::flags);
}

// ---- reassembly -------------------------------------------------------------------

static constexpr uint32_t P = 100; // payload of a datagram in these tests

static mdp::buffer message_of(uint32_t n, uint8_t seed)
{
    mdp::buffer m(n);
    for (uint32_t i = 0; i < n; i++) {
        m.data()[i] = static_cast<std::byte>((i * 7 + seed * 13) & 0xFF);
    }
    return m;
}

// The datagram payload of block b: P bytes, the last padded with zeros.
static mdp::buffer block_data(const mdp::buffer& m, uint32_t b)
{
    mdp::buffer d(P);
    std::memset(d.data(), 0, P);
    uint64_t len = blocks::block_length(m.size(), P, b);
    std::memcpy(d.data(), m.data() + blocks::block_offset(b, P), len);
    return d;
}

static receiver_window::params rparams(size_t max_msgs = 1024, size_t max_bytes = 64u << 20)
{
    receiver_window::params p;
    p.delay = ms(100);
    p.max_retries = 3;
    p.max_message_size = 1u << 20;
    p.min_packet_size = 64;
    p.reassembly_timeout = ms(1000);
    p.budget = std::make_shared<reassembly_budget>(max_bytes, max_msgs);
    return p;
}

// Window of a report: the set of blocks it says are present.
static std::set<uint32_t> present(const std::vector<receiver_window::entry_out>& out, msg_id id)
{
    std::set<uint32_t> s;
    for (auto& e : out) {
        if (e.bits && wire::entry_id(e.word) == id) {
            for (uint32_t i = 0; i < e.count; i++) {
                if (blocks::bit_get(e.bits->cspan(), i)) {
                    s.insert(e.first + i);
                }
            }
        }
    }
    return s;
}

static receiver_window::deliver_fn sink(mdp::buffer& out, bool& got)
{
    return [&out, &got](mdp::buffer& b) {
        out = std::move(b);
        got = true;
        return true;
    };
}

// Every arrival order of the blocks of messages of 2..6 blocks completes the
// message with the right bytes, delivered once, with the plain entry due.
static void every_permutation()
{
    size_t orders = 0;
    for (uint32_t count = 2; count <= 6; count++) {
        const uint32_t n = P * (count - 1) + 37; // the last block carries 37 bytes
        mdp::buffer m = message_of(n, static_cast<uint8_t>(count));
        std::vector<uint32_t> order(count);
        std::iota(order.begin(), order.end(), 0);
        do {
            orders++;
            receiver_window r(rparams());
            mdp::buffer got;
            bool delivered = false;
            auto deliver = sink(got, delivered);
            for (size_t i = 0; i < order.size(); i++) {
                auto d = block_data(m, order[i]);
                auto v = r.add_block({ 3, n, order[i], d.cspan() }, T(10 + i), deliver);
                if (i + 1 < order.size()) {
                    CHECK(v == bv::accepted);
                    CHECK(!delivered);
                    CHECK_EQ(r.incomplete(), 1u);
                    CHECK_EQ(r.reassembly_bytes(), n + 8u);
                } else {
                    CHECK(v == bv::completed);
                }
            }
            CHECK(delivered);
            CHECK(got.size() == n && same(got.cspan(), m.cspan()));
            CHECK_EQ(r.incomplete(), 0u);
            CHECK_EQ(r.reassembly_bytes(), 0u);
            CHECK_EQ(r.confirmed(), 1u);
            CHECK_EQ(r.unsent(), 1u);
            auto out = r.poll(T(100), 100);
            CHECK_EQ(out.size(), 1u); // no report of a complete message
            CHECK(!out[0].bits && out[0].word == raw::received(3));
            // a block of the complete message is a duplicate, its entry is due again
            auto d = block_data(m, order[0]);
            CHECK(r.add_block({ 3, n, order[0], d.cspan() }, T(200), deliver) == bv::duplicate_message);
            CHECK_EQ(r.reassembly_bytes(), 0u);
            // once the sender's watermark passes it, it is stale
            r.on_watermark(3);
            CHECK(r.add_block({ 3, n, order[0], d.cspan() }, T(300), deliver) == bv::stale);
            CHECK(r.empty());
        } while (std::next_permutation(order.begin(), order.end()));
    }
    CHECK_EQ(orders, 2u + 6 + 24 + 120 + 720);
}

static void duplicates_and_reports()
{
    const uint32_t n = P * 9 + 5; // 10 blocks
    mdp::buffer m = message_of(n, 1);
    receiver_window r(rparams());
    mdp::buffer got;
    bool delivered = false;
    auto deliver = sink(got, delivered);
    auto add = [&](uint32_t b, int64_t t) {
        auto d = block_data(m, b);
        return r.add_block({ 8, n, b, d.cspan() }, T(t), deliver);
    };
    CHECK(add(1, 0) == bv::accepted);
    CHECK(add(4, 1) == bv::accepted);
    // the first report is due at once and says exactly what is present
    auto out = r.poll(T(1), 100);
    CHECK_EQ(out.size(), 1u);
    CHECK((present(out, 8) == std::set<uint32_t>{ 1, 4 }));
    CHECK_EQ(out[0].first, 0u);
    CHECK_EQ(out[0].count, 10u); // up to the highest block present rounded to 64, within the message
    // nothing more until something changes
    CHECK(r.poll(T(500), 100).empty());
    // a new block: the next report waits for the period (100 ms after the last)
    CHECK(add(0, 50) == bv::accepted);
    CHECK(r.poll(T(100), 100).empty());
    out = r.poll(T(101), 100);
    CHECK((present(out, 8) == std::set<uint32_t>{ 0, 1, 4 }));
    // a duplicate block does not extend the message's life but is reported again
    CHECK(add(4, 300) == bv::duplicate_block);
    out = r.poll(T(300), 100);
    CHECK((present(out, 8) == std::set<uint32_t>{ 0, 1, 4 }));
    // mismatch: other size, other block length, block beyond the count: nothing changes
    auto d = block_data(m, 2);
    CHECK(r.add_block({ 8, n + 1, 2, d.cspan() }, T(310), deliver) == bv::mismatch);
    CHECK(r.add_block({ 8, n, 2, d.cspan().first(P - 1) }, T(310), deliver) == bv::mismatch);
    CHECK(r.add_block({ 8, n, 10, d.cspan() }, T(310), deliver) == bv::mismatch);
    CHECK_EQ(r.incomplete(), 1u);
    CHECK_EQ(r.reassembly_bytes(), n + 8u);
    for (uint32_t b : { 2u, 3u, 5u, 6u, 7u, 8u }) {
        CHECK(add(b, 320) == bv::accepted);
    }
    CHECK(add(9, 330) == bv::completed);
    CHECK(delivered && same(got.cspan(), m.cspan()));
}

// A message of 300 blocks: the report is cut into windows of 64-aligned blocks that fit the words given.
static void report_windows()
{
    const uint32_t count = 300;
    const uint32_t n = P * (count - 1) + 11;
    mdp::buffer m = message_of(n, 2);
    receiver_window r(rparams());
    mdp::buffer got;
    bool delivered = false;
    auto deliver = sink(got, delivered);
    std::set<uint32_t> have;
    std::mt19937 rng(5);
    for (uint32_t b = 0; b < count; b++) {
        if (rng() % 3 != 0 || b == count - 2) {
            auto d = block_data(m, b);
            CHECK(r.add_block({ 4, n, b, d.cspan() }, T(1), deliver) == bv::accepted);
            have.insert(b);
        }
    }
    CHECK(!have.count(count - 1) || true);
    // 7 words per datagram: a window of 5 words = 320 bits is cut to 320; two windows of 64 would be words 3 each
    std::set<uint32_t> reported;
    size_t datagrams = 0;
    for (; datagrams < 100; datagrams++) {
        auto out = r.poll(T(1), 5); // 2 header words + 3 words of bitmap = 192 blocks at most
        if (out.empty()) {
            break;
        }
        CHECK_EQ(out.size(), 1u);
        CHECK(out[0].words() <= 5);
        CHECK_EQ(out[0].first % 64, 0u);
        for (uint32_t b : present(out, 4)) {
            reported.insert(b);
        }
    }
    CHECK(reported == have);
    CHECK_EQ(datagrams, 2u); // 300 blocks: windows of 192 and 108
    // too little room for even one word of bitmap: nothing is cut
    CHECK(r.poll(T(1000), 2).empty());
}

static void limits_and_expiry()
{
    // instance-wide: 3 messages of 1000 bytes (10 blocks, 8 bytes of bitmap)
    auto params = rparams(3, 3 * 1008 + 500);
    auto budget = params.budget;
    receiver_window r(params);
    receiver_window other(params); // another peer, the same budget
    mdp::buffer m = message_of(1000, 3);
    mdp::buffer got;
    bool delivered = false;
    auto deliver = sink(got, delivered);
    auto add = [&](receiver_window& w, msg_id id, uint32_t b, int64_t t, uint32_t total = 1000) {
        auto d = block_data(m, b);
        return w.add_block({ id, total, b, d.cspan() }, T(t), deliver);
    };
    CHECK(add(r, 1, 0, 0) == bv::accepted);
    CHECK(add(other, 1, 0, 0) == bv::accepted);
    CHECK(add(r, 2, 0, 0) == bv::accepted);
    CHECK_EQ(budget->messages(), 3u);
    CHECK_EQ(budget->bytes(), 3u * 1008);
    // the fourth message, from either peer, is dropped and allocates nothing
    CHECK(add(r, 3, 0, 1) == bv::limit);
    CHECK(add(other, 9, 0, 1) == bv::limit);
    CHECK_EQ(budget->messages(), 3u);
    CHECK_EQ(budget->bytes(), 3u * 1008);
    CHECK_EQ(r.incomplete(), 2u);
    // blocks of the messages that exist are still taken
    CHECK(add(r, 1, 1, 2) == bv::accepted);
    // a size above max_message_size is refused before the budget is asked, as is a datagram below the minimum
    CHECK(add(r, 5, 0, 3, (1u << 20) + 1) == bv::oversized);
    {
        auto d = block_data(m, 0);
        CHECK(r.add_block({ 5, 1000, 0, d.cspan().first(43) }, T(3), deliver) == bv::oversized); // 43 + 20 < 64
    }
    CHECK_EQ(budget->messages(), 3u);
    // expiry: message 2 got nothing new since t=0, 1 got a block at t=2 (restart of its timer)
    CHECK_EQ(r.expire(T(999)), 0u);
    CHECK_EQ(r.expire(T(1000)), 1u); // id 2 (last progress 0)
    CHECK_EQ(r.incomplete(), 1u);
    CHECK_EQ(budget->messages(), 2u);
    CHECK_EQ(budget->bytes(), 2u * 1008);
    // a duplicate block is not progress
    CHECK(add(r, 1, 1, 900) == bv::duplicate_block);
    CHECK_EQ(r.expire(T(1001)), 0u);
    CHECK_EQ(r.expire(T(1002)), 1u); // id 1: last new block at t=2
    CHECK(r.empty());
    CHECK_EQ(budget->messages(), 1u); // the other peer's message
    // room again
    CHECK(add(r, 3, 0, 1100) == bv::accepted);
    // the sender gave up message 3 (its watermark passed it): released at once
    r.on_watermark(3);
    CHECK(r.empty());
    CHECK_EQ(budget->messages(), 1u);
    // the destructor releases what is left
    {
        receiver_window third(params);
        CHECK(add(third, 4, 0, 1200) == bv::accepted);
        CHECK_EQ(budget->messages(), 2u);
    }
    CHECK_EQ(budget->messages(), 1u);
    CHECK_EQ(budget->bytes(), 1008u);
}

// A random flood of first blocks of many messages, completions and expiries:
// the reassembly memory never exceeds the limit and everything is released.
static void memory_bound_under_flood()
{
    const size_t max_bytes = 20000;
    auto params = rparams(8, max_bytes);
    params.max_message_size = 5000;
    auto budget = params.budget;
    receiver_window r(params);
    std::mt19937 rng(77);
    mdp::buffer got;
    bool delivered = false;
    auto deliver = sink(got, delivered);
    std::map<msg_id, uint32_t> sizes;
    size_t accepted = 0, limited = 0;
    for (int step = 0; step < 20000; step++) {
        msg_id id = 1 + rng() % 400;
        uint32_t n = 101 + rng() % 4900;
        n = sizes.emplace(id, n).first->second;
        mdp::buffer m = message_of(n, static_cast<uint8_t>(id));
        uint32_t b = rng() % blocks::block_count(n, P);
        auto d = block_data(m, b);
        auto v = r.add_block({ id, n, b, d.cspan() }, T(step), deliver);
        accepted += v == bv::accepted || v == bv::completed;
        limited += v == bv::limit;
        CHECK(budget->bytes() <= max_bytes);
        CHECK(budget->messages() <= 8);
        CHECK_EQ(r.reassembly_bytes(), budget->bytes());
        if (step % 50 == 0) {
            r.expire(T(step));
        }
        if (step % 997 == 0) {
            r.on_watermark(id);
        }
        if (step % 4 == 0) {
            r.poll(T(step), 50); // reports do not disturb the bound
        }
    }
    CHECK(accepted > 0 && limited > 0);
    r.expire(T(1'000'000));
    r.on_watermark(1000);
    CHECK_EQ(budget->bytes(), 0u);
    CHECK_EQ(budget->messages(), 0u);
}

// The delivery queue refuses the complete message: the last block is not
// recorded, the others stay, and the sender's retransmission completes it.
static void queue_full_at_completion()
{
    receiver_window r(rparams());
    mdp::buffer m = message_of(250, 9); // 3 blocks
    bool open = false;
    mdp::buffer got;
    receiver_window::deliver_fn deliver = [&](mdp::buffer& b) {
        if (!open) {
            return false;
        }
        got = std::move(b);
        return true;
    };
    auto add = [&](uint32_t b, int64_t t) {
        auto d = block_data(m, b);
        return r.add_block({ 6, 250, b, d.cspan() }, T(t), deliver);
    };
    CHECK(add(0, 0) == bv::accepted);
    CHECK(add(1, 0) == bv::accepted);
    CHECK(add(2, 0) == bv::queue_full);
    CHECK_EQ(r.incomplete(), 1u);
    CHECK_EQ(r.confirmed(), 0u);
    auto out = r.poll(T(0), 100);
    CHECK((present(out, 6) == std::set<uint32_t>{ 0, 1 })); // block 2 is not confirmed
    open = true;
    CHECK(add(2, 300) == bv::completed);
    CHECK(same(got.cspan(), m.cspan()));
    CHECK_EQ(r.confirmed(), 1u);
}

// ---- sender ---------------------------------------------------------------------

static sender_window::params sparams(uint32_t retries = 3)
{
    sender_window::params p;
    p.retransmission_timeout = ms(200);
    p.max_retries = retries;
    p.delivery_timeout = ms(1000);
    p.block_payload = P;
    return p;
}

static std::shared_ptr<const mdp::buffer> payload(uint32_t n)
{
    return std::make_shared<const mdp::buffer>(message_of(n, 0));
}

static mdp::buffer bits_of(std::initializer_list<uint32_t> set, uint32_t count)
{
    mdp::buffer b(wire::window_bytes(count));
    std::memset(b.data(), 0, b.size());
    for (uint32_t i : set) {
        blocks::bit_set(b.span(), i);
    }
    return b;
}

static std::vector<uint32_t> blocks_of(const sender_window::actions& a, msg_id id)
{
    std::vector<uint32_t> v;
    for (auto& t : a.retransmit) {
        if (t.id == id) {
            CHECK(t.multipart);
            v.push_back(t.block);
        }
    }
    return v;
}

static void sender_selective()
{
    sender_window s(sparams());
    s.on_sent(1, payload(450), T(0)); // 5 blocks
    CHECK(s.is_multipart(450) && !s.is_multipart(100));
    CHECK_EQ(s.pending(), 1u);
    CHECK_EQ(s.blocks_unsent(), 5u);
    CHECK_EQ(s.watermark(), 0u);
    CHECK(s.poll(T(0)).retransmit.empty()); // nothing is transmitted by poll

    // the room limits what goes out; deadlines start when a block is taken
    auto a = s.take(T(0), 3);
    CHECK((blocks_of(a, 1) == std::vector<uint32_t>{ 0, 1, 2 }));
    CHECK_EQ(a.retransmit[0].attempt, 0u);
    a = s.take(T(50), 10);
    CHECK((blocks_of(a, 1) == std::vector<uint32_t>{ 3, 4 }));
    CHECK_EQ(s.blocks_unsent(), 0u);
    CHECK(s.next_deadline() == T(200));
    CHECK(s.take(T(199), 10).retransmit.empty());

    // the peer has 0, 1, 3, 4 (block 2 was lost): window with a bit per block
    auto bits = bits_of({ 0, 1, 3, 4 }, 5);
    a = s.on_block_entry(1, 0, 5, bits.cspan(), T(60));
    CHECK(a.events.empty());
    CHECK_EQ(a.ignored_entries, 0u);
    CHECK(s.pending() == 1);
    CHECK_EQ(s.watermark(), 0u); // the message is not complete
    // only block 2 is resent, when its own deadline passes
    a = s.take(T(200), 10);
    CHECK((blocks_of(a, 1) == std::vector<uint32_t>{ 2 }));
    CHECK_EQ(a.retransmit[0].attempt, 1u);
    CHECK(s.next_deadline() == T(600)); // 200 * 2
    CHECK(s.take(T(599), 10).retransmit.empty());
    // the plain received entry settles the message
    std::array<uint64_t, 1> e = { raw::received(1) };
    a = s.on_entries(e, T(210));
    CHECK_EQ(a.events.size(), 1u);
    CHECK(a.events[0].kind == ev::received && a.events[0].id == 1);
    CHECK_EQ(s.pending(), 0u);
    CHECK_EQ(s.watermark(), 1u);
    CHECK(s.next_deadline() == T(210 + 1000)); // only the delivery wait is left
    CHECK(s.take(T(5000), 10).retransmit.empty());
}

static void sender_complete_by_bitmap_and_ignored()
{
    sender_window s(sparams());
    s.on_sent(1, payload(450), T(0));
    s.take(T(0), 2); // blocks 0 and 1 out
    // blocks the sender has not sent cannot be confirmed; a window beyond the message is ignored
    auto a = s.on_block_entry(1, 0, 5, bits_of({ 0, 4 }, 5).cspan(), T(1));
    CHECK_EQ(a.ignored_entries, 1u); // block 4: never sent
    a = s.on_block_entry(1, 3, 3, bits_of({ 0 }, 3).cspan(), T(1));
    CHECK_EQ(a.ignored_entries, 1u); // 3..5 beyond 5 blocks
    a = s.on_block_entry(9, 0, 5, bits_of({ 0 }, 5).cspan(), T(1));
    CHECK_EQ(a.ignored_entries, 1u); // no such message
    s.take(T(1), 10);                // 2, 3, 4 out
    // a report in two windows completes the message without the plain entry
    a = s.on_block_entry(1, 0, 3, bits_of({ 0, 1, 2 }, 3).cspan(), T(2));
    CHECK(a.events.empty());
    a = s.on_block_entry(1, 3, 2, bits_of({ 0, 1 }, 2).cspan(), T(3)); // window starting at 3
    CHECK_EQ(a.events.size(), 1u);
    CHECK(a.events[0].kind == ev::received);
    CHECK_EQ(s.pending(), 0u);
    CHECK_EQ(s.watermark(), 1u);
    // a report after completion is ignored
    a = s.on_block_entry(1, 0, 3, bits_of({ 0, 1, 2 }, 3).cspan(), T(4));
    CHECK_EQ(a.ignored_entries, 1u);
    // the old report cannot undo a confirmed block (merge by OR): nothing to undo after completion either
    CHECK(s.take(T(10000), 10).retransmit.empty());
}

static void sender_abandons_and_orders()
{
    {
        sender_window s(sparams(1));
        s.on_sent(1, payload(250), T(0)); // 3 blocks
        s.on_sent(2, payload(40), T(0));  // single packet: transmitted by the caller, not by take()
        s.on_sent(3, payload(150), T(0)); // 2 blocks
        // FIFO across messages: message 1 first, then 3
        auto a = s.take(T(0), 4);
        CHECK((blocks_of(a, 1) == std::vector<uint32_t>{ 0, 1, 2 }));
        CHECK((blocks_of(a, 3) == std::vector<uint32_t>{ 0 }));
        CHECK_EQ(s.blocks_unsent(), 1u);
        // single-packet retransmissions come from poll(), never from take()
        auto p = s.poll(T(200));
        CHECK_EQ(p.retransmit.size(), 1u);
        CHECK_EQ(p.retransmit[0].id, 2u);
        CHECK(!p.retransmit[0].multipart);
        // due blocks first (in deadline order), limited by the room; then the unsent block
        a = s.take(T(200), 2);
        CHECK_EQ(a.retransmit.size(), 2u);
        CHECK_EQ(a.retransmit[0].attempt, 1u);
        CHECK_EQ(a.retransmit[1].attempt, 1u);
        CHECK_EQ(s.blocks_unsent(), 1u);
    }
    {
        // retries used up: the message is abandoned, all its state is erased
        sender_window s(sparams(1));
        s.on_sent(1, payload(150), T(0));
        CHECK_EQ(s.take(T(0), 10).retransmit.size(), 2u);
        CHECK_EQ(s.take(T(200), 10).retransmit.size(), 2u); // retransmission 1
        auto a = s.take(T(599), 10);
        CHECK(a.retransmit.empty() && a.events.empty());
        a = s.take(T(600), 10);
        CHECK(a.retransmit.empty());
        CHECK_EQ(a.events.size(), 1u);
        CHECK(a.events[0].kind == ev::timeout && a.events[0].id == 1);
        CHECK_EQ(s.pending(), 0u);
        CHECK_EQ(s.watermark(), 1u);
        CHECK(s.next_deadline() == time_point::max());
        CHECK(!s.block_wanted(1, 0));
    }
}

int main()
{
    arithmetic();
    wire_forms();
    every_permutation();
    duplicates_and_reports();
    report_windows();
    limits_and_expiry();
    memory_bound_under_flood();
    queue_full_at_completion();
    sender_selective();
    sender_complete_by_bitmap_and_ignored();
    sender_abandons_and_orders();
    return CHECK_RESULT();
}
