#include "payload.h"

#include "mutation.h"

#include <array>
#include <cstring>

namespace peer::payload {

namespace {

using crc_tables = std::array<std::array<uint32_t, 256>, 8>;

const crc_tables& tables()
{
    static const crc_tables t = [] {
        crc_tables x{};
        for (uint32_t i = 0; i < 256; i++) {
            uint32_t c = i;
            for (int k = 0; k < 8; k++) {
                c = (c & 1) ? 0xEDB88320u ^ (c >> 1) : c >> 1;
            }
            x[0][i] = c;
        }
        for (uint32_t i = 0; i < 256; i++) {
            for (int s = 1; s < 8; s++) {
                x[s][i] = (x[s - 1][i] >> 8) ^ x[0][x[s - 1][i] & 0xFF];
            }
        }
        return x;
    }();
    return t;
}

void put64(std::byte* p, uint64_t v)
{
    for (int i = 0; i < 8; i++) {
        p[i] = static_cast<std::byte>(v >> (8 * i));
    }
}

void put32(std::byte* p, uint32_t v)
{
    for (int i = 0; i < 4; i++) {
        p[i] = static_cast<std::byte>(v >> (8 * i));
    }
}

uint64_t get64(const std::byte* p)
{
    uint64_t v = 0;
    for (int i = 0; i < 8; i++) {
        v |= static_cast<uint64_t>(static_cast<uint8_t>(p[i])) << (8 * i);
    }
    return v;
}

uint32_t get32(const std::byte* p)
{
    uint32_t v = 0;
    for (int i = 0; i < 4; i++) {
        v |= static_cast<uint32_t>(static_cast<uint8_t>(p[i])) << (8 * i);
    }
    return v;
}

uint64_t mix(uint64_t x)
{
    x += 0x9E3779B97F4A7C15ull;
    x = (x ^ (x >> 30)) * 0xBF58476D1CE4E5B9ull;
    x = (x ^ (x >> 27)) * 0x94D049BB133111EBull;
    return x ^ (x >> 31);
}

// The fill word number i of a message.
uint64_t fill_word(const header& h, uint64_t i)
{
    return mix((static_cast<uint64_t>(h.src) << 32 ^ h.seq) * 0x9E3779B97F4A7C15ull +
               static_cast<uint64_t>(h.k) * 0xD6E8FEB86659FD93ull + i);
}

void write_fill(std::span<std::byte> body, const header& h)
{
    uint64_t i = 0;
    size_t off = 0;
    for (; off + 8 <= body.size(); off += 8, i++) {
        put64(body.data() + off, fill_word(h, i));
    }
    if (off < body.size()) {
        std::byte tail[8];
        put64(tail, fill_word(h, i));
        std::memcpy(body.data() + off, tail, body.size() - off);
    }
}

bool fill_ok(std::span<const std::byte> body, const header& h)
{
    uint64_t i = 0;
    size_t off = 0;
    for (; off + 8 <= body.size(); off += 8, i++) {
        if (get64(body.data() + off) != fill_word(h, i)) {
            return false;
        }
    }
    if (off < body.size()) {
        std::byte tail[8];
        put64(tail, fill_word(h, i));
        return std::memcmp(body.data() + off, tail, body.size() - off) == 0;
    }
    return true;
}

// The checksum of the whole payload, the crc field read as zero.
uint32_t payload_crc(std::span<const std::byte> in)
{
    constexpr size_t crc_off = header_size - 4;
    static const std::byte zero[4] = {};
    uint32_t c = crc32(0, in.first(crc_off));
    c = crc32(c, std::span<const std::byte>(zero, 4));
    return crc32(c, in.subspan(header_size));
}

} // namespace

uint32_t crc32(uint32_t crc, std::span<const std::byte> data)
{
    const auto& t = tables();
    uint32_t c = ~crc;
    const std::byte* p = data.data();
    size_t n = data.size();
    while (n >= 8) {
        uint32_t lo = get32(p) ^ c;
        uint32_t hi = get32(p + 4);
        c = t[7][lo & 0xFF] ^ t[6][(lo >> 8) & 0xFF] ^ t[5][(lo >> 16) & 0xFF] ^ t[4][lo >> 24] ^ t[3][hi & 0xFF] ^
            t[2][(hi >> 8) & 0xFF] ^ t[1][(hi >> 16) & 0xFF] ^ t[0][hi >> 24];
        p += 8;
        n -= 8;
    }
    while (n--) {
        c = t[0][(c ^ static_cast<uint8_t>(*p++)) & 0xFF] ^ (c >> 8);
    }
    return ~c;
}

void build(std::span<std::byte> out, header h, bool verify)
{
    h.size = static_cast<uint32_t>(out.size());
    h.crc = 0;
    std::byte* p = out.data();
    put64(p, h.magic);
    put32(p + 8, static_cast<uint32_t>(h.k));
    put32(p + 12, h.src);
    put64(p + 16, h.seq);
    put64(p + 24, h.send_ts);
    put64(p + 32, h.ref_seq);
    put64(p + 40, h.ref_ts);
    put32(p + 48, h.size);
    put32(p + 52, 0);
    if (verify) {
        write_fill(out.subspan(header_size), h);
        put32(p + 52, payload_crc(out));
#ifdef MDP_MUTATIONS
        if (mutation::active("corrupt_after_crc") && h.k != kind::eos && h.seq % 7 == 0 && out.size() > header_size) {
            out[header_size] ^= std::byte{ 1 }; // after the checksum was computed
        }
#endif
    }
}

problem check(std::span<const std::byte> in, bool verify, header& h)
{
    if (in.size() < header_size) {
        return problem::too_short;
    }
    const std::byte* p = in.data();
    h.magic = get64(p);
    if (h.magic != magic) {
        return problem::bad_magic;
    }
    h.k = static_cast<kind>(get32(p + 8));
    h.src = get32(p + 12);
    h.seq = get64(p + 16);
    h.send_ts = get64(p + 24);
    h.ref_seq = get64(p + 32);
    h.ref_ts = get64(p + 40);
    h.size = get32(p + 48);
    h.crc = get32(p + 52);
    if (h.k != kind::data && h.k != kind::request && h.k != kind::response && h.k != kind::eos) {
        return problem::bad_kind;
    }
    if (h.size != in.size()) {
        return problem::bad_size;
    }
    if (!verify) {
        return problem::none;
    }
    if (payload_crc(in) != h.crc) {
        return problem::bad_crc;
    }
    return fill_ok(in.subspan(header_size), h) ? problem::none : problem::bad_fill;
}

} // namespace peer::payload
