#include "wire.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <span>
#include <vector>
#ifdef __x86_64__
#include <nmmintrin.h>
#elifdef __ARM_FEATURE_CRC32
#include <arm_acle.h>
#endif

namespace mdp::wire {

uint64_t get_u64(std::span<const std::byte, word_bytes> in)
{
    uint64_t v = 0;
    for (size_t i = 0; i < word_bytes; i++) {
        // cppcheck-suppress useStlAlgorithm ; a byte loop on the data path
        v = (v << bits_per_byte) | static_cast<uint8_t>(in[i]);
    }
    return v;
}

uint32_t get_u32(std::span<const std::byte, 4> in)
{
    uint32_t v = 0;
    for (size_t i = 0; i < 4; i++) {
        // cppcheck-suppress useStlAlgorithm ; a byte loop on the data path
        v = (v << bits_per_byte) | static_cast<uint8_t>(in[i]);
    }
    return v;
}

void put_u64(std::span<std::byte, word_bytes> out, uint64_t v)
{
    for (size_t i = 0; i < word_bytes; i++) {
        out[word_bytes - 1 - i] = static_cast<std::byte>(v >> (bits_per_byte * i));
    }
}

void put_u32(std::span<std::byte, 4> out, uint32_t v)
{
    for (size_t i = 0; i < 4; i++) {
        out[3 - i] = static_cast<std::byte>(v >> (bits_per_byte * i));
    }
}

void encode_header(const header& h, std::span<std::byte, header_size> out)
{
    put_u64(out.subspan<offset_flags_and_id, word_bytes>(), (static_cast<uint64_t>(h.flags) << id_bits) | (h.id & id_mask));
    put_u32(out.subspan<offset_size, 4>(), h.size);
    put_u32(out.subspan<offset_block, 4>(), h.block);
    put_u32(out.subspan<offset_checksum, 4>(), h.crc);
}

header decode_header(std::span<const std::byte, header_size> in)
{
    header h;
    const uint64_t fid = get_u64(in.subspan<offset_flags_and_id, word_bytes>());
    h.flags = static_cast<uint8_t>(fid >> id_bits);
    h.id = fid & id_mask;
    h.size = get_u32(in.subspan<offset_size, 4>());
    h.block = get_u32(in.subspan<offset_block, 4>());
    h.crc = get_u32(in.subspan<offset_checksum, 4>());
    return h;
}

namespace {

// NOLINTBEGIN(cppcoreguidelines-avoid-magic-numbers): CRC-32C: slicing by eight, and the 8, 4, 2 and 1 byte instructions
// CRC-32C (Castagnoli), reflected polynomial 0x82F63B78. The register is kept
// un-inverted between calls: start 0xFFFFFFFF, the result is complemented.
constexpr uint32_t crc32c_poly = 0x82F63B78U;
constexpr uint32_t crc32c_start = 0xFFFFFFFFU;
// The parts of three_parts, in bytes (multiples of 8): three long ones are all but 16 bytes of a 4 KiB block, three short
// ones all but 16 of a 1 KiB one.
constexpr size_t crc_part_long = 1360;
constexpr size_t crc_part_short = 336;

using crc_tables = std::array<std::array<uint32_t, 256>, 8>;

const crc_tables& tables()
{
    static constexpr crc_tables t = [] {
        crc_tables x{};
        for (uint32_t i = 0; i < 256; i++) {
            uint32_t c = i;
            for (size_t k = 0; k < 8; k++) {
                c = (c & 1U) != 0 ? (crc32c_poly ^ (c >> 1U)) : (c >> 1U);
            }
            x[0][i] = c;
        }
        for (uint32_t i = 0; i < 256; i++) {
            for (size_t k = 1; k < 8; k++) {
                x[k][i] = (x[k - 1][i] >> 8U) ^ x[0][x[k - 1][i] & 0xFFU];
            }
        }
        return x;
    }();
    return t;
}

// Portable: eight bytes per step on little-endian hosts, one otherwise.
uint32_t update_software(uint32_t crc, std::span<const std::byte> data)
{
    const auto& t = tables();
    const std::byte* p = data.data();
    size_t n = data.size();
    if constexpr (std::endian::native == std::endian::little) {
        while (n >= 8) {
            uint64_t v = 0;
            std::memcpy(&v, p, 8);
            v ^= crc;
            crc = t[7][v & 0xFFU] ^ t[6][(v >> 8U) & 0xFFU] ^ t[5][(v >> 16U) & 0xFFU] ^ t[4][(v >> 24U) & 0xFFU] ^
                  t[3][(v >> 32U) & 0xFFU] ^ t[2][(v >> 40U) & 0xFFU] ^ t[1][(v >> 48U) & 0xFFU] ^ t[0][v >> 56U];
            p += 8;
            n -= 8;
        }
    }
    while (n > 0) {
        crc = t[0][(crc ^ std::to_integer<uint32_t>(*p)) & 0xFFU] ^ (crc >> 8U);
        p++;
        n--;
    }
    return crc;
}

// The effect on the register of a run of zero bytes. It is linear over the bits of the register: `of(c)` is the xor of
// what it makes of each of the four bytes of `c`.
struct zero_run
{
    std::array<std::array<uint32_t, 256>, 4> part{};

    [[nodiscard]] constexpr uint32_t of(uint32_t c) const
    {
        return part[0][c & 0xFFU] ^ part[1][(c >> 8U) & 0xFFU] ^ part[2][(c >> 16U) & 0xFFU] ^ part[3][c >> 24U];
    }
};

// A linear map of the register: the images of its 32 bits.
using register_map = std::array<uint32_t, 32>;

constexpr uint32_t apply(const register_map& m, uint32_t v)
{
    uint32_t r = 0;
    for (size_t i = 0; v != 0; i++, v >>= 1U) {
        if ((v & 1U) != 0) {
            r ^= m[i];
        }
    }
    return r;
}

// The map of `bytes` zero bytes, by squaring that of one zero bit.
constexpr zero_run zeros(uint64_t bytes)
{
    register_map step{}; // one zero bit
    step[0] = crc32c_poly;
    for (size_t i = 1; i < 32; i++) {
        step[i] = 1U << (i - 1);
    }
    register_map all{};
    for (size_t i = 0; i < 32; i++) {
        all[i] = 1U << i;
    }
    for (uint64_t bits = bytes * 8; bits != 0; bits >>= 1U) {
        register_map next{};
        if ((bits & 1U) != 0) {
            for (size_t i = 0; i < 32; i++) {
                next[i] = apply(step, all[i]);
            }
            all = next;
        }
        for (size_t i = 0; i < 32; i++) {
            next[i] = apply(step, step[i]);
        }
        step = next;
    }
    zero_run z;
    for (size_t k = 0; k < 4; k++) {
        for (uint32_t b = 0; b < 256; b++) {
            z.part[k][b] = apply(all, b << (8 * k));
        }
    }
    return z;
}

// Three parts of `Part` bytes side by side: the instruction takes a new operand every cycle and answers after three, so
// one stream leaves two thirds of the unit idle. The parts are joined by what the bytes after each would have done to it.
template<size_t Part>
struct three_parts
{
    // cppcheck-suppress unusedStructMember ; read as Parts:: in update_three
    static constexpr size_t part = Part;
    // cppcheck-suppress unusedStructMember ; read as Parts:: in update_three
    static constexpr zero_run one = zeros(Part);
    // cppcheck-suppress unusedStructMember ; read as Parts:: in update_three
    static constexpr zero_run two = zeros(2 * Part);
};

#if defined(__x86_64__) && (defined(__GNUC__) || defined(__clang__))
#define MDP_CRC32C_X86 1 // NOLINT(cppcoreguidelines-macro-usage): selects the compiled implementation
// As many triples of `Parts` as the data hold, from `p` on; returns the register after them.
template<class Parts>
__attribute__((target("sse4.2"))) uint32_t update_three(uint32_t crc, const std::byte*& p, size_t& n)
{
    while (n >= 3 * Parts::part) {
        uint64_t a = crc;
        uint64_t b = 0;
        uint64_t c = 0;
        for (size_t i = 0; i < Parts::part; i += 8) {
            uint64_t u = 0;
            uint64_t v = 0;
            uint64_t w = 0;
            std::memcpy(&u, p + i, 8);
            std::memcpy(&v, p + Parts::part + i, 8);
            std::memcpy(&w, p + (2 * Parts::part) + i, 8);
            a = _mm_crc32_u64(a, u);
            b = _mm_crc32_u64(b, v);
            c = _mm_crc32_u64(c, w);
        }
        crc = Parts::two.of(static_cast<uint32_t>(a)) ^ Parts::one.of(static_cast<uint32_t>(b)) ^ static_cast<uint32_t>(c);
        p += 3 * Parts::part;
        n -= 3 * Parts::part;
    }
    return crc;
}

__attribute__((target("sse4.2"))) uint32_t update_x86(uint32_t crc, std::span<const std::byte> data)
{
    const std::byte* p = data.data();
    size_t n = data.size();
    crc = update_three<three_parts<crc_part_long>>(crc, p, n);
    crc = update_three<three_parts<crc_part_short>>(crc, p, n);
    uint64_t c = crc;
    while (n >= 8) {
        uint64_t v = 0;
        std::memcpy(&v, p, 8);
        c = _mm_crc32_u64(c, v);
        p += 8;
        n -= 8;
    }
    auto c32 = static_cast<uint32_t>(c);
    if (n >= 4) {
        uint32_t v = 0;
        std::memcpy(&v, p, 4);
        c32 = _mm_crc32_u32(c32, v);
        p += 4;
        n -= 4;
    }
    if (n >= 2) {
        uint16_t v = 0;
        std::memcpy(&v, p, 2);
        c32 = _mm_crc32_u16(c32, v);
        p += 2;
        n -= 2;
    }
    if (n >= 1) {
        c32 = _mm_crc32_u8(c32, static_cast<uint8_t>(*p));
    }
    return c32;
}
#elifdef __ARM_FEATURE_CRC32
#define MDP_CRC32C_ARM 1 // NOLINT(cppcoreguidelines-macro-usage): selects the compiled implementation
uint32_t update_arm(uint32_t crc, std::span<const std::byte> data)
{
    const std::byte* p = data.data();
    size_t n = data.size();
    while (n >= 8) {
        uint64_t v = 0;
        std::memcpy(&v, p, 8);
        crc = __crc32cd(crc, v);
        p += 8;
        n -= 8;
    }
    while (n > 0) {
        crc = __crc32cb(crc, static_cast<uint8_t>(*p));
        p++;
        n--;
    }
    return crc;
}
#endif
// NOLINTEND(cppcoreguidelines-avoid-magic-numbers)

using update_fn = uint32_t (*)(uint32_t, std::span<const std::byte>);

// The choice is read from the processor's feature flags on every call (a load
// and a test): the library keeps no state of its own for it.
update_fn choose_update()
{
#ifdef MDP_CRC32C_X86
    if (__builtin_cpu_supports("sse4.2")) {
        return update_x86;
    }
#elifdef MDP_CRC32C_ARM
    return update_arm;
#endif
    return update_software;
}

} // namespace

bool crc32c_hardware()
{
    return choose_update() != update_software;
}

uint32_t crc32c(std::span<const std::byte> a, std::span<const std::byte> b)
{
    update_fn f = choose_update();
    return ~f(f(crc32c_start, a), b);
}

uint32_t crc32c_software(std::span<const std::byte> a, std::span<const std::byte> b)
{
    return ~update_software(update_software(crc32c_start, a), b);
}

uint32_t checksum(std::span<const std::byte, header_size> header_bytes, std::span<const std::byte> payload)
{
    return crc32c(header_bytes.first<offset_checksum>(), payload);
}

void seal(std::span<std::byte, header_size> header_bytes, std::span<const std::byte> payload, bool enabled)
{
    put_u32(header_bytes.subspan<offset_checksum, 4>(), enabled ? checksum(header_bytes, payload) : 0);
}

void encode_confirmation(std::span<std::byte> out, uint64_t watermark, uint64_t incarnation, std::span<const uint64_t> entries)
{
    put_u64(out.subspan<0, word_bytes>(), watermark);
    put_u64(out.subspan<word_bytes, word_bytes>(), incarnation);
    for (size_t i = 0; i < entries.size(); i++) {
        put_u64(out.subspan(confirmation_prefix_bytes + (word_bytes * i)).first<word_bytes>(), entries[i]);
    }
}

void encode_closing(std::span<std::byte> out, uint64_t incarnation, std::span<const uint64_t> ids)
{
    put_u64(out.subspan<0, word_bytes>(), incarnation);
    for (size_t i = 0; i < ids.size(); i++) {
        put_u64(out.subspan(closing_prefix_bytes + (word_bytes * i)).first<word_bytes>(), make_entry(entry_refused, ids[i]));
    }
}

uint64_t parsed::closing_incarnation() const
{
    return get_u64(payload.first<word_bytes>());
}

uint64_t parsed::watermark() const
{
    return get_u64(payload.first<word_bytes>());
}

uint64_t parsed::incarnation() const
{
    return get_u64(payload.subspan<word_bytes, word_bytes>());
}

size_t parse_entry_word(std::span<const std::byte> payload, size_t offset, entry_view& out, malformed_reason& why)
{
    if (offset > payload.size() || payload.size() - offset < word_bytes) {
        why = malformed_reason::confirmation_size;
        return 0;
    }
    const uint64_t w = get_u64(payload.subspan(offset).first<word_bytes>());
    out = entry_view{};
    out.word = w;
    out.type = entry_type(w);
    out.id = entry_id(w);
    if (out.type != entry_received && out.type != entry_blocks && out.type != entry_refused) {
        why = malformed_reason::flags;
        return 0;
    }
    if (out.id == 0 || out.id > id_limit) {
        why = malformed_reason::id;
        return 0;
    }
    return word_bytes;
}

size_t parse_bitmap(std::span<const std::byte> payload, size_t offset, uint64_t blocks, entry_view& out, malformed_reason& why)
{
    const size_t bytes = window_bytes(blocks);
    if (blocks == 0 || offset > payload.size() || bytes > payload.size() - offset) {
        why = malformed_reason::block;
        return 0;
    }
    out.bits = payload.subspan(offset, bytes);
    // the bits from `blocks` on are zero
    for (size_t i = blocks; i < bytes * bits_per_byte; i++) {
        if ((static_cast<uint8_t>(out.bits[i / bits_per_byte]) & (1U << (i % bits_per_byte))) != 0U) {
            why = malformed_reason::block;
            return 0;
        }
    }
    return bytes;
}

void append_blocks_entry(std::vector<uint64_t>& words, uint64_t id, std::span<const std::byte> bits)
{
    words.push_back(make_entry(entry_blocks, id));
    for (size_t i = 0; i + word_bytes <= bits.size(); i += word_bytes) {
        words.push_back(get_u64(bits.subspan(i).first<word_bytes>()));
    }
}

namespace {

// The incarnation word of a service datagram: not 0 and nothing above its bits.
bool valid_incarnation(uint64_t incarnation)
{
    return incarnation != 0 && (incarnation & ~incarnation_mask) == 0;
}

// The three judges of parse(), by kind. Each is given what the header declares and the payload; each either sets r.cls
// and returns malformed_reason::none, or says why the datagram is malformed.
malformed_reason judge_data(parsed& r, size_t block_size)
{
    const bool block = r.h.flags == flag_multipart;
    if ((r.h.flags != 0 && !block) || (!block && r.h.block != 0)) {
        return malformed_reason::flags;
    }
    if (r.h.id == 0 || r.h.id > id_limit) {
        return malformed_reason::id;
    }
    if (block) {
        const uint64_t count = (uint64_t{ r.h.size } + block_size - 1) / block_size;
        if (r.h.size <= block_size || r.h.block >= count ||
            r.payload.size() != (r.h.block + 1 < count ? block_size : r.h.size - ((count - 1) * block_size))) {
            return malformed_reason::block;
        }
    } else if (r.h.size == 0) {
        return malformed_reason::empty_message;
    }
    r.cls = pkt_class::data;
    return malformed_reason::none;
}

malformed_reason judge_closing(parsed& r, size_t block_size)
{
    if (r.h.size < closing_prefix_bytes || r.h.size % word_bytes != 0 || r.h.size > block_size) {
        return malformed_reason::confirmation_size;
    }
    if (!valid_incarnation(r.closing_incarnation())) {
        return malformed_reason::flags;
    }
    for (size_t off = closing_prefix_bytes; off < r.payload.size(); off += word_bytes) {
        entry_view v;
        malformed_reason why = malformed_reason::none;
        if (parse_entry_word(r.payload, off, v, why) == 0) {
            return why;
        }
        if (v.type != entry_refused) {
            return malformed_reason::flags;
        }
    }
    r.cls = pkt_class::closing;
    return malformed_reason::none;
}

malformed_reason judge_confirmation(parsed& r, size_t block_size)
{
    if (r.h.size < confirmation_prefix_bytes || r.h.size % word_bytes != 0 || r.h.size > block_size) {
        return malformed_reason::confirmation_size;
    }
    const uint64_t watermark = r.watermark();
    if (entry_type(watermark) != 0) {
        return malformed_reason::flags;
    }
    if (entry_id(watermark) > id_limit) {
        return malformed_reason::id;
    }
    if (!valid_incarnation(r.incarnation())) {
        return malformed_reason::flags;
    }
    // Entries of one word are checked here; the first blocks entry has a bitmap whose
    // length is known only to the reader that knows the message (for_each_entry).
    for (size_t off = confirmation_prefix_bytes; off < r.payload.size(); off += word_bytes) {
        entry_view v;
        malformed_reason why = malformed_reason::none;
        if (parse_entry_word(r.payload, off, v, why) == 0) {
            return why;
        }
        if (v.type == entry_refused) {
            return malformed_reason::flags;
        }
        if (v.type == entry_blocks) {
            break;
        }
    }
    r.cls = r.h.size == confirmation_prefix_bytes ? pkt_class::heartbeat : pkt_class::confirmation;
    return malformed_reason::none;
}

malformed_reason judge_service(parsed& r, size_t block_size)
{
    const uint8_t rest = r.h.flags & static_cast<uint8_t>(~flag_service);
    if ((uint32_t{ rest } & ~uint32_t{ flag_service_type_mask }) != 0 || r.h.block != 0) {
        return malformed_reason::flags;
    }
    if (rest == service_closing) {
        return judge_closing(r, block_size);
    }
    if (rest == service_confirmation) {
        return judge_confirmation(r, block_size);
    }
    r.cls = pkt_class::other;
    return malformed_reason::none;
}

} // namespace

parsed parse(std::span<const std::byte> datagram, bool truncated, bool verify_checksum, size_t block_size)
{
    parsed r;
    const auto bad = [&r](malformed_reason why) {
        r.cls = pkt_class::malformed;
        r.why = why;
        return r;
    };
    if (datagram.size() < header_size) {
        return bad(malformed_reason::short_header);
    }
    const auto header_bytes = datagram.first<header_size>();
    r.h = decode_header(header_bytes);
    const size_t available = datagram.size() - header_size;
    const bool block = r.h.flags == flag_multipart;
    if (truncated || (!block && r.h.size > std::min<size_t>(available, block_size))) {
        return bad(malformed_reason::size_exceeds_datagram);
    }
    // A block declares the size of the whole message; its payload is the rest of the datagram.
    r.payload = datagram.subspan(header_size, block ? available : r.h.size);
    if (verify_checksum && r.h.crc != checksum(header_bytes, r.payload)) {
        return bad(malformed_reason::checksum);
    }
    const malformed_reason why = (r.h.flags & flag_service) == 0 ? judge_data(r, block_size) : judge_service(r, block_size);
    return why == malformed_reason::none ? r : bad(why);
}

} // namespace mdp::wire
