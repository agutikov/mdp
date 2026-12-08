// Wire format: fixed byte vectors (computed independently with a bitwise CRC-32C in python),
// round trips, and the validation rules of parse().
#include "check.h"

#include "raw_packets.h"
#include "wire.h"

#include <array>
#include <vector>
#include <cstring>
#include <string>

using namespace mdp::wire;

constexpr size_t B = 1024; // block size of the vectors

// Hex text to bytes.
static mdp::buffer hex(const std::string& s)
{
    mdp::buffer b(s.size() / 2);
    for (size_t i = 0; i < b.size(); i++) {
        b.data()[i] = static_cast<std::byte>(std::stoi(s.substr(2 * i, 2), nullptr, 16));
    }
    return b;
}

static bool same(std::span<const std::byte> a, const mdp::buffer& b)
{
    return a.size() == b.size() && (a.empty() || std::memcmp(a.data(), b.data(), a.size()) == 0);
}

static std::span<const std::byte> text(const char* s)
{
    return { reinterpret_cast<const std::byte*>(s), std::strlen(s) };
}

static void incarnations()
{
    // 42 bits of milliseconds, 14 bits of process id; ordered by time first
    CHECK_EQ(make_incarnation(1, 0), uint64_t{ 1 } << 14);
    CHECK_EQ(make_incarnation(1, 0x4001), (uint64_t{ 1 } << 14) | 1u); // the pid is cut to 14 bits
    CHECK(make_incarnation(5, 16383) < make_incarnation(6, 0));
    CHECK(make_incarnation(5, 1) < make_incarnation(5, 2));
    CHECK_EQ(make_incarnation(1'700'000'000'000, 4242), raw::peer_incarnation);
    CHECK(make_incarnation(1'700'000'000'000, 1) <= incarnation_mask); // fits 56 bits until the year 2109
    CHECK(next_incarnation(10, 5) == 10);
    CHECK(next_incarnation(5, 5) > 5);
    CHECK(next_incarnation(4, 5) > 5);
}

static void crc_and_integers()
{
    // CRC-32C check value and the test patterns of RFC 3720 (iSCSI)
    CHECK_EQ(crc32c(text("123456789")), 0xE3069283u);
    CHECK_EQ(crc32c(text("12345"), text("6789")), 0xE3069283u); // concatenation
    CHECK_EQ(crc32c({}), 0u);
    CHECK_EQ(crc32c(raw::filled(32, 0x00).cspan()), 0x8A9136AAu);
    CHECK_EQ(crc32c(raw::filled(32, 0xFF).cspan()), 0x62A8AB43u);
    {
        mdp::buffer up(32), down(32);
        for (size_t i = 0; i < 32; i++) {
            up.data()[i] = static_cast<std::byte>(i);
            down.data()[i] = static_cast<std::byte>(31 - i);
        }
        CHECK_EQ(crc32c(up.cspan()), 0x46DD794Eu);
        CHECK_EQ(crc32c(down.cspan()), 0x113FDB5Cu);
    }
    // the hardware routine (when there is one) and the portable one agree for
    // every length and alignment, and across a split of the input
    mdp::buffer data(300);
    uint32_t x = 12345;
    for (size_t i = 0; i < data.size(); i++) {
        x = x * 1664525u + 1013904223u;
        data.data()[i] = static_cast<std::byte>(x >> 24);
    }
    for (size_t off = 0; off < 9; off++) {
        for (size_t n = 0; n + off <= 280; n++) {
            auto s = data.cspan().subspan(off, n);
            CHECK_EQ(crc32c(s), crc32c_software(s));
            size_t cut = n / 3;
            CHECK_EQ(crc32c(s.first(cut), s.subspan(cut)), crc32c_software(s));
        }
    }
    // longer inputs are computed in three parts side by side: every length from below one triple to past the longest, the
    // block sizes with a header in front, and several triples
    mdp::buffer longer(20000);
    for (size_t i = 0; i < longer.size(); i++) {
        x = x * 1664525u + 1013904223u;
        longer.data()[i] = static_cast<std::byte>(x >> 24);
    }
    std::vector<size_t> lengths;
    for (size_t n = 280; n <= 4400; n++) {
        lengths.push_back(n);
    }
    for (const size_t n : { 8160u, 8192u, 8208u, 12247u, 16384u, 19990u }) {
        lengths.push_back(n);
    }
    for (const size_t n : lengths) {
        const auto s = longer.cspan().subspan(n % 8, n);
        const uint32_t expected = crc32c_software(s);
        CHECK_EQ(crc32c(s), expected);
        CHECK_EQ(crc32c(s.first(16), s.subspan(16)), expected);
    }

    std::array<std::byte, 8> w{};
    put_u64(w, 0x0102030405060708ull);
    CHECK(w[0] == std::byte{ 1 } && w[7] == std::byte{ 8 });
    CHECK_EQ(get_u64(w), 0x0102030405060708ull);
    std::array<std::byte, 4> d{};
    put_u32(d, 0xA1B2C3D4u);
    CHECK(d[0] == std::byte{ 0xA1 } && d[3] == std::byte{ 0xD4 });
    CHECK_EQ(get_u32(d), 0xA1B2C3D4u);
}

static size_t count_entries(const parsed& p)
{
    size_t n = 0;
    p.for_each_word_entry([&](const entry_view&) { n++; });
    return n;
}

static uint64_t nth_entry(const parsed& p, size_t i)
{
    uint64_t w = 0;
    size_t n = 0;
    p.for_each_word_entry([&](const entry_view& v) {
        if (n++ == i) {
            w = v.word;
        }
    });
    return w;
}

static void vectors()
{
    // Data message: id 0x0102030405, payload "abcd".
    mdp::buffer data = hex("00000001020304050000000400000000084d99b261626364");
    header h;
    h.id = 0x0102030405;
    h.size = 4;
    std::array<std::byte, header_size> hb{};
    encode_header(h, hb);
    seal(hb, text("abcd"), true);
    CHECK(same(hb, mdp::buffer(data.cspan().first(20))));
    auto p = parse(data.cspan(), false, true, B);
    CHECK(p.cls == pkt_class::data);
    CHECK_EQ(p.h.id, 0x0102030405u);
    CHECK_EQ(p.h.flags, 0u);
    CHECK(p.payload.size() == 4 && std::memcmp(p.payload.data(), "abcd", 4) == 0);

    // Heartbeat: watermark 7, the sender's incarnation (raw::peer_incarnation), answering no run.
    mdp::buffer hb7 = hex("810000000000000000000010000000009d4f7d0100000000000000070062f3f95a001092");
    p = parse(hb7.cspan(), false, true, B);
    CHECK(p.cls == pkt_class::heartbeat);
    CHECK_EQ(p.watermark(), 7u);
    CHECK_EQ(count_entries(p), 0u);
    CHECK(same(raw::confirmation(7, {}).cspan(), hb7));
    CHECK_EQ(p.incarnation(), raw::peer_incarnation);
    CHECK_EQ(p.answers(), 0u);

    // The same heartbeat answering the run 0x123456789abc of the receiver (the header id field).
    mdp::buffer hb7a = hex("8100123456789abc0000001000000000cbfdcff800000000000000070062f3f95a001092");
    p = parse(hb7a.cspan(), false, true, B);
    CHECK(p.cls == pkt_class::heartbeat);
    CHECK_EQ(p.answers(), 0x123456789abcull);
    CHECK_EQ(p.incarnation(), raw::peer_incarnation);
    CHECK(same(raw::confirmation(7, {}, 0x123456789abcull).cspan(), hb7a));

    // Confirmation: watermark 5, received 10 and 11.
    mdp::buffer conf =
        hex("81000000000000000000002000000000f6a3f0e600000000000000050062f3f95a001092400000000000000a400000000000000b");
    p = parse(conf.cspan(), false, true, B);
    CHECK(p.cls == pkt_class::confirmation);
    CHECK_EQ(p.watermark(), 5u);
    CHECK_EQ(count_entries(p), 2u);
    CHECK_EQ(entry_type(nth_entry(p, 0)), entry_received);
    CHECK_EQ(entry_id(nth_entry(p, 0)), 10u);
    CHECK_EQ(entry_type(nth_entry(p, 1)), entry_received);
    CHECK_EQ(entry_id(nth_entry(p, 1)), 11u);
    CHECK(same(raw::confirmation(5, { raw::received(10), raw::received(11) }).cspan(), conf));

    // encode_confirmation
    mdp::buffer out(32);
    std::array<uint64_t, 2> e = { raw::received(10), raw::received(11) };
    encode_confirmation(out.span(), 5, raw::peer_incarnation, e);
    CHECK(same(conf.cspan().subspan(20), out));

    header back = decode_header(std::span<const std::byte, header_size>(data.data(), header_size));
    CHECK_EQ(back.id, 0x0102030405u);
    CHECK_EQ(back.size, 4u);
    CHECK_EQ(back.crc, 0x084d99b2u);
}

static malformed_reason why(const mdp::buffer& b, bool crc = true, bool truncated = false)
{
    auto p = parse(b.cspan(), truncated, crc, B);
    return p.cls == pkt_class::malformed ? p.why : malformed_reason::none;
}

static void validation()
{
    mdp::buffer ok = raw::datagram(0, 1, raw::filled(10, 1).cspan());
    CHECK(parse(ok.cspan(), false, true, B).cls == pkt_class::data);

    // shorter than the header: never read past the datagram
    for (size_t n = 0; n < header_size; n++) {
        CHECK(why(mdp::buffer(ok.cspan().first(n))) == malformed_reason::short_header);
    }
    // declared size larger than the bytes received
    CHECK(why(raw::datagram(0, 1, raw::filled(50, 1).cspan(), 500)) == malformed_reason::size_exceeds_datagram);
    CHECK(why(raw::datagram(0, 1, raw::filled(50, 1).cspan(), 0xFFFFFFF0u)) == malformed_reason::size_exceeds_datagram);
    CHECK(why(raw::datagram(0x81, 0, {}, 0xFFFFFFF0u)) == malformed_reason::size_exceeds_datagram);
    CHECK(why(ok, true, true) == malformed_reason::size_exceeds_datagram); // kernel truncated
    // trailing bytes beyond the declared size are not part of the message
    mdp::buffer padded(ok.size() + 5);
    std::memcpy(padded.data(), ok.data(), ok.size());
    CHECK(parse(padded.cspan(), false, true, B).cls == pkt_class::data);
    CHECK_EQ(parse(padded.cspan(), false, true, B).payload.size(), 10u);

    // checksum: any flipped bit is detected, unless checking is off
    for (size_t i = 0; i < ok.size(); i++) {
        for (int bit = 0; bit < 8; bit += 3) {
            mdp::buffer c{ ok.cspan() };
            c.data()[i] ^= static_cast<std::byte>(1 << bit);
            auto p = parse(c.cspan(), false, true, B);
            CHECK(p.cls == pkt_class::malformed);
        }
    }
    mdp::buffer unsealed = raw::datagram(0, 1, raw::filled(10, 1).cspan(), -1, false);
    CHECK(why(unsealed) == malformed_reason::checksum);
    CHECK(why(unsealed, false) == malformed_reason::none);

    // flags
    CHECK(why(raw::datagram(0x20, 1, raw::filled(4, 1).cspan())) == malformed_reason::block); // a block of a message that fits
    CHECK(why(raw::datagram(0x30, 1, raw::filled(4, 1).cspan())) == malformed_reason::flags);
    CHECK(why(raw::datagram(0x10, 1, raw::filled(4, 1).cspan())) == malformed_reason::flags);
    CHECK(why(raw::datagram(0x40, 1, raw::filled(4, 1).cspan())) == malformed_reason::flags);
    CHECK(why(raw::datagram(0x81 | 0x40, 0, raw::words({ 0 }).cspan())) == malformed_reason::flags);
    CHECK(why(raw::datagram(0x81 | 0x20, 0, raw::words({ 0 }).cspan())) == malformed_reason::flags);
    CHECK(why(raw::datagram(0x81 | 0x10, 0, raw::words({ 0 }).cspan())) == malformed_reason::flags);
    // unknown service type: class other, not inspected
    CHECK(parse(raw::datagram(0x83, 0, {}).cspan(), false, true, B).cls == pkt_class::other);
    CHECK(parse(raw::datagram(0x8F, 0, raw::filled(3, 1).cspan()).cspan(), false, true, B).cls == pkt_class::other);

    // ids and sizes of data messages
    CHECK(why(raw::datagram(0, 0, raw::filled(4, 1).cspan())) == malformed_reason::id);
    CHECK(why(raw::datagram(0, id_limit + 1, raw::filled(4, 1).cspan())) == malformed_reason::id);
    CHECK(why(raw::datagram(0, id_limit, raw::filled(4, 1).cspan())) == malformed_reason::none);
    CHECK(why(raw::datagram(0, 1, {})) == malformed_reason::empty_message);

    // confirmations
    CHECK(why(raw::datagram(0x81, 0, {})) == malformed_reason::confirmation_size);
    CHECK(why(raw::datagram(0x81, 0, raw::filled(12, 0).cspan())) == malformed_reason::confirmation_size);
    CHECK(why(raw::datagram(0x81, 0, raw::words({ 7 }).cspan())) == malformed_reason::confirmation_size); // no incarnation word
    // the incarnation word: not 0, 56 bits at most; the run answered (header id field) is any value
    CHECK(why(raw::confirmation(0, {}, 0, 0)) == malformed_reason::flags);
    CHECK(why(raw::confirmation(0, {}, 0, uint64_t{ 1 } << 56)) == malformed_reason::flags);
    CHECK(why(raw::confirmation(0, {}, 0, incarnation_mask)) == malformed_reason::none);
    CHECK(why(raw::confirmation(0, {}, incarnation_mask, 1)) == malformed_reason::none);
    CHECK(why(raw::confirmation(id_limit + 1, {})) == malformed_reason::id);
    CHECK(why(raw::confirmation(id_limit, {})) == malformed_reason::none);
    CHECK(why(raw::confirmation(raw::received(3), {})) == malformed_reason::flags); // flags on the watermark
    CHECK(why(raw::confirmation(0, { 10 })) == malformed_reason::flags);            // entry without a type
    CHECK(why(raw::confirmation(0, { raw::received(10) | (uint64_t{ 8 } << 56) })) == malformed_reason::flags); // both types
    CHECK(why(raw::confirmation(0, { make_entry(0x04, 10) })) == malformed_reason::flags);
    CHECK(why(raw::confirmation(0, { raw::received(0) })) == malformed_reason::id);
    CHECK(why(raw::confirmation(0, { raw::received(10), raw::received(id_limit + 1) })) == malformed_reason::id);
    CHECK(why(raw::confirmation(0, { raw::received(10), raw::received(11) })) == malformed_reason::none);
    // the entry type 0x08 of the removed second confirmation is not assigned
    CHECK(why(raw::confirmation(0, { raw::received(10), raw::unassigned_entry(11) })) == malformed_reason::flags);

    // a header-only datagram of 20 bytes claiming 0 bytes: data, empty
    CHECK(why(raw::datagram(0, 1, {})) == malformed_reason::empty_message);
}

// The closing notice: a fixed vector (checksum computed independently with a bitwise CRC-32C), the round trip, and
// every shape that is not one.
static void closing_notice()
{
    // Notice of incarnation 0x102 that answers the run 7 of its reader and refuses the ids 5 and 9.
    mdp::buffer vec = hex("820000000000000700000018000000009df44bad000000000000010204000000000000050400000000000009");
    auto p = parse(vec.cspan(), false, true, B);
    CHECK(p.cls == pkt_class::closing);
    CHECK_EQ(p.closing_incarnation(), 0x102u);
    CHECK_EQ(p.answers(), 7u);
    std::vector<uint64_t> ids;
    p.for_each_refused([&](uint64_t id) { ids.push_back(id); });
    CHECK(ids == (std::vector<uint64_t>{ 5, 9 }));

    mdp::buffer payload(24);
    const uint64_t refused[] = { 5, 9 };
    encode_closing(payload.span(), 0x102, refused);
    header h;
    h.flags = flag_service | service_closing;
    h.id = 7;
    h.size = 24;
    std::array<std::byte, header_size> hb{};
    encode_header(h, hb);
    seal(hb, payload.cspan(), true);
    CHECK(same(hb, mdp::buffer(vec.cspan().first(20))));
    CHECK(same(payload.cspan(), mdp::buffer(vec.cspan().subspan(20))));

    // A notice that names nothing is the incarnation word alone.
    auto empty = raw::datagram(flag_service | service_closing, 0, raw::words({ 0x102 }).cspan());
    p = parse(empty.cspan(), false, true, B);
    CHECK(p.cls == pkt_class::closing);
    CHECK_EQ(p.answers(), 0u);
    p.for_each_refused([&](uint64_t) { CHECK(false); });

    auto notice = [&](std::initializer_list<uint64_t> w, int64_t size = -1) {
        return parse(raw::datagram(flag_service | service_closing, 0, raw::words(w).cspan(), size).cspan(), false, true, B);
    };
    const uint64_t refuse5 = make_entry(entry_refused, 5);
    CHECK(notice({ 0x102, refuse5 }).cls == pkt_class::closing);
    CHECK(notice({ 0 }).why == malformed_reason::flags);                                    // no incarnation
    CHECK(notice({ uint64_t{ 1 } << 56 | 1 }).why == malformed_reason::flags);              // more than 56 bits
    CHECK(notice({ 0x102, make_entry(entry_received, 5) }).why == malformed_reason::flags); // not a refusal
    CHECK(notice({ 0x102, make_entry(entry_refused, 0) }).why == malformed_reason::id);
    CHECK(notice({ 0x102, make_entry(entry_refused, id_limit + 1) }).why == malformed_reason::id);
    CHECK(notice({ 0x102, 0 }).why == malformed_reason::flags); // an entry of type 0
    CHECK(why(raw::datagram(flag_service | service_closing, 0, {})) == malformed_reason::confirmation_size);
    CHECK(why(raw::datagram(flag_service | service_closing, 0, raw::filled(12, 1).cspan())) ==
          malformed_reason::confirmation_size);
    CHECK(why(raw::datagram(flag_service | service_closing, 0, raw::filled(B + 8, 1).cspan(), B + 8)) ==
          malformed_reason::size_exceeds_datagram);
    // as many ids as one block holds
    std::vector<uint64_t> many(B / 8 - 1, refuse5);
    mdp::buffer big(B);
    encode_closing(big.span(), 0x102, std::vector<uint64_t>(many.size(), 5));
    CHECK(parse(raw::datagram(flag_service | service_closing, 0, big.cspan()).cspan(), false, true, B).cls ==
          pkt_class::closing);

    // A refused entry belongs to a closing notice only: a confirmation that carries one is malformed.
    auto bad_confirmation = raw::datagram(flag_service | service_confirmation, 0, raw::words({ 0, 0x102, refuse5 }).cspan());
    CHECK(why(bad_confirmation) == malformed_reason::flags);
    auto after_blocks = raw::confirmation(0, { make_entry(entry_blocks, 3), 0, make_entry(entry_refused, 5) }, 0);
    auto q = parse(after_blocks.cspan(), false, true, B); // the entry after a bitmap is read by the walk, not here
    CHECK(q.cls == pkt_class::confirmation);
    CHECK(q.for_each_entry([](uint64_t) { return uint64_t{ 1 }; }, [](const entry_view&) {}) == walk::malformed);
}

int main()
{
    crc_and_integers();
    incarnations();
    vectors();
    validation();
    closing_notice();
    return CHECK_RESULT();
}
