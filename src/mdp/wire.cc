#include "wire.h"

#include <array>

namespace mdp::wire {

uint64_t get_u64(std::span<const std::byte, 8> in)
{
    uint64_t v = 0;
    for (size_t i = 0; i < 8; i++) {
        v = (v << 8) | static_cast<uint8_t>(in[i]);
    }
    return v;
}

uint32_t get_u32(std::span<const std::byte, 4> in)
{
    uint32_t v = 0;
    for (size_t i = 0; i < 4; i++) {
        v = (v << 8) | static_cast<uint8_t>(in[i]);
    }
    return v;
}

void put_u64(std::span<std::byte, 8> out, uint64_t v)
{
    for (size_t i = 0; i < 8; i++) {
        out[7 - i] = static_cast<std::byte>(v >> (8 * i));
    }
}

void put_u32(std::span<std::byte, 4> out, uint32_t v)
{
    for (size_t i = 0; i < 4; i++) {
        out[3 - i] = static_cast<std::byte>(v >> (8 * i));
    }
}

void encode_header(const header& h, std::span<std::byte, header_size> out)
{
    put_u64(out.subspan<0, 8>(), (static_cast<uint64_t>(h.flags) << 56) | (h.id & id_mask));
    put_u32(out.subspan<8, 4>(), h.size);
    put_u32(out.subspan<12, 4>(), h.block);
    put_u32(out.subspan<16, 4>(), h.crc);
}

header decode_header(std::span<const std::byte, header_size> in)
{
    header h;
    uint64_t fid = get_u64(in.subspan<0, 8>());
    h.flags = static_cast<uint8_t>(fid >> 56);
    h.id = fid & id_mask;
    h.size = get_u32(in.subspan<8, 4>());
    h.block = get_u32(in.subspan<12, 4>());
    h.crc = get_u32(in.subspan<16, 4>());
    return h;
}

namespace {

const std::array<uint32_t, 256>& crc_table()
{
    static const std::array<uint32_t, 256> table = [] {
        std::array<uint32_t, 256> t{};
        for (uint32_t i = 0; i < 256; i++) {
            uint32_t c = i;
            for (int k = 0; k < 8; k++) {
                c = (c & 1) ? (0xEDB88320u ^ (c >> 1)) : (c >> 1);
            }
            t[i] = c;
        }
        return t;
    }();
    return table;
}

uint32_t crc_update(uint32_t crc, std::span<const std::byte> data)
{
    const auto& t = crc_table();
    for (std::byte b : data) {
        crc = t[(crc ^ static_cast<uint8_t>(b)) & 0xFF] ^ (crc >> 8);
    }
    return crc;
}

} // namespace

uint32_t crc32(std::span<const std::byte> a, std::span<const std::byte> b)
{
    return ~crc_update(crc_update(0xFFFFFFFFu, a), b);
}

uint32_t checksum(std::span<const std::byte, header_size> header_bytes, std::span<const std::byte> payload)
{
    return crc32(header_bytes.first<16>(), payload);
}

void seal(std::span<std::byte, header_size> header_bytes, std::span<const std::byte> payload, bool enabled)
{
    put_u32(header_bytes.subspan<16, 4>(), enabled ? checksum(header_bytes, payload) : 0);
}

void encode_confirmation(std::span<std::byte> out, uint64_t watermark, std::span<const uint64_t> entries)
{
    put_u64(out.subspan<0, 8>(), watermark);
    for (size_t i = 0; i < entries.size(); i++) {
        put_u64(out.subspan(8 * (i + 1)).first<8>(), entries[i]);
    }
}

uint64_t parsed::watermark() const
{
    return get_u64(payload.first<8>());
}

size_t parsed::entry_count() const
{
    size_t n = 0;
    for_each_entry([&](const entry_view&) { n++; });
    return n;
}

uint64_t parsed::entry(size_t i) const
{
    uint64_t w = 0;
    size_t n = 0;
    for_each_entry([&](const entry_view& v) {
        if (n++ == i) {
            w = v.word;
        }
    });
    return w;
}

size_t parse_entry(std::span<const std::byte> payload, size_t offset, entry_view& out, malformed_reason& why)
{
    if (offset > payload.size() || payload.size() - offset < 8) {
        why = malformed_reason::confirmation_size;
        return 0;
    }
    uint64_t w = get_u64(payload.subspan(offset).first<8>());
    out = entry_view{};
    out.word = w;
    out.type = entry_type(w);
    out.id = entry_id(w);
    if (out.type != entry_received && out.type != entry_delivered && out.type != entry_blocks) {
        why = malformed_reason::flags;
        return 0;
    }
    if (out.id == 0 || out.id > id_limit) {
        why = malformed_reason::id;
        return 0;
    }
    if (out.type != entry_blocks) {
        return 8;
    }
    if (payload.size() - offset < 16) {
        why = malformed_reason::block;
        return 0;
    }
    uint64_t w1 = get_u64(payload.subspan(offset + 8).first<8>());
    out.first = static_cast<uint32_t>(w1 >> 32);
    out.count = static_cast<uint32_t>(w1);
    size_t bytes = window_bytes(out.count);
    if (out.count == 0 || bytes > payload.size() - offset - 16) {
        why = malformed_reason::block;
        return 0;
    }
    out.bits = payload.subspan(offset + 16, bytes);
    // the bits from `count` on are zero
    for (size_t i = out.count; i < bytes * 8; i++) {
        if (static_cast<uint8_t>(out.bits[i / 8]) & (1u << (i % 8))) {
            why = malformed_reason::block;
            return 0;
        }
    }
    return 16 + bytes;
}

void append_blocks_entry(std::vector<uint64_t>& words,
                         uint64_t id,
                         uint32_t first,
                         uint32_t count,
                         std::span<const std::byte> bits)
{
    words.push_back(make_entry(entry_blocks, id));
    words.push_back((static_cast<uint64_t>(first) << 32) | count);
    for (size_t i = 0; i + 8 <= bits.size(); i += 8) {
        words.push_back(get_u64(bits.subspan(i).first<8>()));
    }
}

parsed parse(std::span<const std::byte> datagram, bool truncated, bool verify_checksum)
{
    parsed r;
    auto bad = [&r](malformed_reason why) {
        r.cls = pkt_class::malformed;
        r.why = why;
        return r;
    };
    if (datagram.size() < header_size) {
        return bad(malformed_reason::short_header);
    }
    auto header_bytes = datagram.first<header_size>();
    r.h = decode_header(header_bytes);
    size_t available = datagram.size() - header_size;
    const bool block = r.h.flags == flag_multipart;
    if (truncated || (!block && r.h.size > available)) {
        return bad(malformed_reason::size_exceeds_datagram);
    }
    // A block declares the size of the whole message; its payload is the rest of the datagram.
    r.payload = datagram.subspan(header_size, block ? available : r.h.size);
    if (verify_checksum && r.h.crc != checksum(header_bytes, r.payload)) {
        return bad(malformed_reason::checksum);
    }
    if ((r.h.flags & flag_service) == 0) {
        if ((r.h.flags != 0 && !block) || (!block && r.h.block != 0)) {
            return bad(malformed_reason::flags);
        }
        if (r.h.id == 0 || r.h.id > id_limit) {
            return bad(malformed_reason::id);
        }
        if (block) {
            if (r.payload.empty() || r.h.size <= r.payload.size() ||
                r.h.block >= (uint64_t{ r.h.size } + r.payload.size() - 1) / r.payload.size()) {
                return bad(malformed_reason::block);
            }
            r.cls = pkt_class::data;
            return r;
        }
        if (r.h.size == 0) {
            return bad(malformed_reason::empty_message);
        }
        r.cls = pkt_class::data;
        return r;
    }
    uint8_t rest = r.h.flags & static_cast<uint8_t>(~flag_service);
    if ((rest & ~flag_service_type_mask) != 0 || r.h.block != 0) {
        return bad(malformed_reason::flags);
    }
    if (rest != service_confirmation) {
        r.cls = pkt_class::other;
        return r;
    }
    if (r.h.size < 8 || r.h.size % 8 != 0) {
        return bad(malformed_reason::confirmation_size);
    }
    uint64_t w = r.watermark();
    if (entry_type(w) != 0) {
        return bad(malformed_reason::flags);
    }
    if (entry_id(w) > id_limit) {
        return bad(malformed_reason::id);
    }
    for (size_t off = 8; off < r.payload.size();) {
        entry_view v;
        malformed_reason why = malformed_reason::none;
        size_t n = parse_entry(r.payload, off, v, why);
        if (n == 0) {
            return bad(why);
        }
        off += n;
    }
    r.cls = r.h.size == 8 ? pkt_class::heartbeat : pkt_class::confirmation;
    return r;
}

} // namespace mdp::wire
