#include "payload.h"

#include "mutation.h" // NOLINT(misc-include-cleaner): used inside #ifdef MDP_MUTATIONS

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <span>

namespace peer::payload {

namespace {

constexpr unsigned bits_per_byte = 8;

// NOLINTBEGIN(cppcoreguidelines-avoid-magic-numbers): CRC-32 (IEEE, reflected polynomial 0xEDB88320), slicing by eight
using crc_tables = std::array<std::array<uint32_t, 256>, 8>;

const crc_tables& tables()
{
    static const crc_tables t = [] {
        crc_tables x{};
        for (uint32_t i = 0; i < 256; i++) {
            uint32_t c = i;
            for (size_t k = 0; k < 8; k++) {
                c = (c & 1U) != 0 ? 0xEDB88320U ^ (c >> 1U) : c >> 1U;
            }
            x[0][i] = c;
        }
        for (uint32_t i = 0; i < 256; i++) {
            for (size_t s = 1; s < 8; s++) {
                x[s][i] = (x[s - 1][i] >> 8U) ^ x[0][x[s - 1][i] & 0xFFU];
            }
        }
        return x;
    }();
    return t;
}
// NOLINTEND(cppcoreguidelines-avoid-magic-numbers)

void put64(std::byte* p, uint64_t v)
{
    for (size_t i = 0; i < word64_bytes; i++) {
        p[i] = static_cast<std::byte>(v >> (bits_per_byte * i));
    }
}

void put32(std::byte* p, uint32_t v)
{
    for (size_t i = 0; i < word32_bytes; i++) {
        p[i] = static_cast<std::byte>(v >> (bits_per_byte * i));
    }
}

uint64_t get64(const std::byte* p)
{
    uint64_t v = 0;
    for (size_t i = 0; i < word64_bytes; i++) {
        v |= static_cast<uint64_t>(static_cast<uint8_t>(p[i])) << (bits_per_byte * i);
    }
    return v;
}

uint32_t get32(const std::byte* p)
{
    uint32_t v = 0;
    for (size_t i = 0; i < word32_bytes; i++) {
        v |= static_cast<uint32_t>(static_cast<uint8_t>(p[i])) << (bits_per_byte * i);
    }
    return v;
}

// NOLINTBEGIN(cppcoreguidelines-avoid-magic-numbers): the constants of splitmix64, and an odd multiplier for the kind
uint64_t mix(uint64_t x)
{
    x += 0x9E3779B97F4A7C15ULL;
    x = (x ^ (x >> 30U)) * 0xBF58476D1CE4E5B9ULL;
    x = (x ^ (x >> 27U)) * 0x94D049BB133111EBULL;
    return x ^ (x >> 31U);
}

// The fill word number i of a message.
uint64_t fill_word(const header& h, uint64_t i)
{
    return mix(((static_cast<uint64_t>(h.src) << 32U ^ h.seq) * 0x9E3779B97F4A7C15ULL) +
               (static_cast<uint64_t>(h.k) * 0xD6E8FEB86659FD93ULL) + i);
}
// NOLINTEND(cppcoreguidelines-avoid-magic-numbers)

void write_fill(std::span<std::byte> body, const header& h)
{
    uint64_t i = 0;
    size_t off = 0;
    for (; off + word64_bytes <= body.size(); off += word64_bytes, i++) {
        put64(body.data() + off, fill_word(h, i));
    }
    if (off < body.size()) {
        std::array<std::byte, word64_bytes> tail{};
        put64(tail.data(), fill_word(h, i));
        std::memcpy(body.data() + off, tail.data(), body.size() - off);
    }
}

bool fill_ok(std::span<const std::byte> body, const header& h)
{
    uint64_t i = 0;
    size_t off = 0;
    for (; off + word64_bytes <= body.size(); off += word64_bytes, i++) {
        if (get64(body.data() + off) != fill_word(h, i)) {
            return false;
        }
    }
    if (off < body.size()) {
        std::array<std::byte, word64_bytes> tail{};
        put64(tail.data(), fill_word(h, i));
        return std::memcmp(body.data() + off, tail.data(), body.size() - off) == 0;
    }
    return true;
}

// The checksum of the whole payload, the crc field read as zero.
uint32_t payload_crc(std::span<const std::byte> in)
{
    static constexpr std::array<std::byte, word32_bytes> zero{};
    uint32_t c = crc32(0, in.first(offset_crc));
    c = crc32(c, zero);
    return crc32(c, in.subspan(header_size));
}

} // namespace

// NOLINTBEGIN(cppcoreguidelines-avoid-magic-numbers): CRC-32, slicing by eight
uint32_t crc32(uint32_t crc, std::span<const std::byte> data)
{
    const auto& t = tables();
    uint32_t c = ~crc;
    const std::byte* p = data.data();
    size_t n = data.size();
    while (n >= 8) {
        const uint32_t lo = get32(p) ^ c;
        const uint32_t hi = get32(p + 4);
        c = t[7][lo & 0xFFU] ^ t[6][(lo >> 8U) & 0xFFU] ^ t[5][(lo >> 16U) & 0xFFU] ^ t[4][lo >> 24U] ^ t[3][hi & 0xFFU] ^
            t[2][(hi >> 8U) & 0xFFU] ^ t[1][(hi >> 16U) & 0xFFU] ^ t[0][hi >> 24U];
        p += 8;
        n -= 8;
    }
    while (n-- != 0) {
        c = t[0][(c ^ std::to_integer<uint32_t>(*p++)) & 0xFFU] ^ (c >> 8U);
    }
    return ~c;
}
// NOLINTEND(cppcoreguidelines-avoid-magic-numbers)

void build(std::span<std::byte> out, header h, bool verify)
{
    h.size = static_cast<uint32_t>(out.size());
    h.crc = 0;
    std::byte* p = out.data();
    put64(p + offset_magic, h.magic);
    put32(p + offset_kind, static_cast<uint32_t>(h.k));
    put32(p + offset_src, h.src);
    put64(p + offset_seq, h.seq);
    put64(p + offset_send_ts, h.send_ts);
    put64(p + offset_ref_seq, h.ref_seq);
    put64(p + offset_ref_ts, h.ref_ts);
    put32(p + offset_size, h.size);
    put32(p + offset_crc, 0);
    if (verify) {
        write_fill(out.subspan(header_size), h);
        put32(p + offset_crc, payload_crc(out));
#ifdef MDP_MUTATIONS
        constexpr uint64_t corrupted_every = 7;
        if (mutation::active("corrupt_after_crc") && h.k != kind::eos && h.seq % corrupted_every == 0 &&
            out.size() > header_size) {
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
    h.magic = get64(p + offset_magic);
    if (h.magic != magic) {
        return problem::bad_magic;
    }
    h.k = static_cast<kind>(get32(p + offset_kind));
    h.src = get32(p + offset_src);
    h.seq = get64(p + offset_seq);
    h.send_ts = get64(p + offset_send_ts);
    h.ref_seq = get64(p + offset_ref_seq);
    h.ref_ts = get64(p + offset_ref_ts);
    h.size = get32(p + offset_size);
    h.crc = get32(p + offset_crc);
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
