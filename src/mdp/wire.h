#pragma once

// Wire format: the one place that serializes and parses datagrams.
//
// A datagram is a 20-byte header followed by `msg_size` payload bytes. All
// multi-byte fields are in network byte order:
//
//   bytes  0..7   flags (top byte) and message id (low 56 bits)
//   bytes  8..11  msg_size: payload bytes that follow the header
//   bytes 12..15  block sequence number (0 for single-packet messages)
//   bytes 16..19  CRC-32C of bytes 0..15 followed by the payload; 0 when the
//                 sender computes no checksum
//
// A data datagram has flags 0 (a message that fits one datagram) or the
// multipart flag (one block of a larger message: `msg_size` is then the size of
// the whole message, `block` the index of the block, and the payload is the
// rest of the datagram: block_size bytes for every block but the last, which
// carries the rest of the message; see blocks.h). A service datagram has the
// service flag; its type is the confirmation or the closing notice. A confirmation's payload is the
// sender's watermark word, the sender's incarnation word, then zero or more
// entries; the id field of its header names the incarnation of the receiver's
// run that the sender answers (0: it knows none). A closing notice (the sender is
// stopping: it takes no new peers and no new message ids) has the sender's incarnation word,
// then zero or more refused entries naming the ids it refused; the id field of its header
// is as in a confirmation. An entry starts
// with a word that has its type in the top byte and a message id in the low 56
// bits; the blocks entry continues with the bitmap of all blocks of the message
// (ceil(blocks / 64) words), whose length the reader knows from the message.

#include "mdp/buffer.h"
#include "mdp/config.h"

#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <span>
#include <vector>

namespace mdp::wire {

constexpr size_t header_size = datagram_header_size;

// What the layouts are made of.
constexpr size_t word_bytes = 8; // one word of a payload, and the first word of the header (flags and id)
constexpr unsigned bits_per_byte = 8;
constexpr size_t bits_per_word = word_bytes * bits_per_byte;
constexpr unsigned id_bits = 56; // of a word that holds an id; the byte above them holds the flags or the type

// Where the fields of the header start. The checksum covers the header bytes before it, and the payload.
constexpr size_t offset_flags_and_id = 0;
constexpr size_t offset_size = 8;
constexpr size_t offset_block = 12;
constexpr size_t offset_checksum = 16;

constexpr uint8_t flag_service = 0x80;
constexpr uint8_t flag_multipart = 0x20;
constexpr uint8_t flag_service_type_mask = 0x0F;
constexpr uint8_t service_confirmation = 0x01;
constexpr uint8_t service_closing = 0x02;

// Entry types of a confirmation: the message (all of it) is held by the receiver, which is the one
// confirmation of a message (the sender finishes the message when it reads it); some blocks of a multi-block
// message were received (the bitmap of all its blocks follows). The refused entry is in a closing notice only: the
// message was refused because the sender of the notice is closing. Any other type is malformed.
constexpr uint8_t entry_received = 0x40;
constexpr uint8_t entry_blocks = 0x20;
constexpr uint8_t entry_refused = 0x04;

constexpr uint64_t id_mask = (1ULL << id_bits) - 1;

// An incarnation names one run of an instance: 56 bits, never 0, ordered by
// start time (milliseconds since the epoch in the high 42 bits), the low 14 bits
// are the process id, which separates two runs started in the same millisecond.
// It travels in the incarnation word of every confirmation and, as the run the
// confirmation answers, in the id field of its header.
constexpr uint64_t incarnation_mask = id_mask;
constexpr unsigned incarnation_pid_bits = 14;
constexpr uint64_t make_incarnation(uint64_t start_ms, uint64_t pid)
{
    return (start_ms << incarnation_pid_bits) | (pid & ((1ULL << incarnation_pid_bits) - 1));
}
// An incarnation that is certainly greater than `than` (an explicit reset).
constexpr uint64_t next_incarnation(uint64_t candidate, uint64_t than)
{
    return candidate > than ? candidate : than + (1ULL << incarnation_pid_bits);
}
// Ids above this are not produced and not accepted (see the id space notes).
constexpr uint64_t id_limit = 1ULL << 53U;

struct header
{
    uint8_t flags = 0;
    uint64_t id = 0;
    uint32_t size = 0;
    uint32_t block = 0;
    uint32_t crc = 0;
};

// Class of a datagram (docs/statistics.md) and why a malformed one is.
enum class pkt_class : uint8_t
{
    data,
    confirmation,
    heartbeat,
    closing,
    other,
    malformed,
};

enum class malformed_reason : uint8_t
{
    none,
    short_header,
    size_exceeds_datagram,
    confirmation_size,
    flags,
    checksum,
    id,
    empty_message,
    block, // a block datagram or a blocks entry that contradicts itself
};

// The words of the format are big-endian. Defined here, so that reading and writing a header is a few instructions in
// whatever translation unit does it.
template<class T>
constexpr T big_endian(T v)
{
    return std::endian::native == std::endian::little ? std::byteswap(v) : v;
}

inline uint64_t get_u64(std::span<const std::byte, word_bytes> in)
{
    uint64_t v = 0;
    std::memcpy(&v, in.data(), sizeof(v));
    return big_endian(v);
}

inline uint32_t get_u32(std::span<const std::byte, 4> in)
{
    uint32_t v = 0;
    std::memcpy(&v, in.data(), sizeof(v));
    return big_endian(v);
}

inline void put_u64(std::span<std::byte, word_bytes> out, uint64_t v)
{
    v = big_endian(v);
    std::memcpy(out.data(), &v, sizeof(v));
}

inline void put_u32(std::span<std::byte, 4> out, uint32_t v)
{
    v = big_endian(v);
    std::memcpy(out.data(), &v, sizeof(v));
}

// Writes the 20 header bytes of `h` (h.crc as given).
inline void encode_header(const header& h, std::span<std::byte, header_size> out)
{
    put_u64(out.subspan<offset_flags_and_id, word_bytes>(), (static_cast<uint64_t>(h.flags) << id_bits) | (h.id & id_mask));
    put_u32(out.subspan<offset_size, 4>(), h.size);
    put_u32(out.subspan<offset_block, 4>(), h.block);
    put_u32(out.subspan<offset_checksum, 4>(), h.crc);
}

inline header decode_header(std::span<const std::byte, header_size> in)
{
    const uint64_t fid = get_u64(in.subspan<offset_flags_and_id, word_bytes>());
    return {
        .flags = static_cast<uint8_t>(fid >> id_bits),
        .id = fid & id_mask,
        .size = get_u32(in.subspan<offset_size, 4>()),
        .block = get_u32(in.subspan<offset_block, 4>()),
        .crc = get_u32(in.subspan<offset_checksum, 4>()),
    };
}

// CRC-32C (Castagnoli, as iSCSI) of the concatenation of `a` and `b`: with the
// processor's instruction where there is one, otherwise in software; the
// result is the same.
uint32_t crc32c(std::span<const std::byte> a, std::span<const std::byte> b = {});

// The portable implementation alone: what crc32c() computes without the instruction, whatever the processor.
uint32_t crc32c_software(std::span<const std::byte> a, std::span<const std::byte> b = {});

// Whether crc32c() uses a hardware instruction on this processor.
bool crc32c_hardware();

// Checksum of a datagram: header bytes 0..15 and the payload.
uint32_t checksum(std::span<const std::byte, header_size> header_bytes, std::span<const std::byte> payload);

// Stores the checksum of (header_bytes, payload) into the header's crc field,
// or 0 when `enabled` is false.
void seal(std::span<std::byte, header_size> header_bytes, std::span<const std::byte> payload, bool enabled);

// An entry word: type in the top byte, id below.
constexpr uint64_t make_entry(uint8_t type, uint64_t id)
{
    return (static_cast<uint64_t>(type) << id_bits) | (id & id_mask);
}
constexpr uint8_t entry_type(uint64_t word)
{
    return static_cast<uint8_t>(word >> id_bits);
}
constexpr uint64_t entry_id(uint64_t word)
{
    return word & id_mask;
}

// Serializes a confirmation payload: watermark, incarnation, then entries
// (big-endian). `out` must hold 8 * (2 + entries.size()) bytes.
void encode_confirmation(std::span<std::byte> out, uint64_t watermark, uint64_t incarnation, std::span<const uint64_t> entries);

// Serializes a closing notice payload: the sender's incarnation, then one refused entry per id
// (big-endian). `out` must hold 8 * (1 + ids.size()) bytes.
void encode_closing(std::span<std::byte> out, uint64_t incarnation, std::span<const uint64_t> ids);

// Words of a closing notice before the entries: the incarnation.
constexpr size_t closing_prefix_bytes = word_bytes;

// Words of a confirmation before the entries: the watermark and the incarnation.
constexpr size_t confirmation_prefix_words = 2;
constexpr size_t confirmation_prefix_bytes = word_bytes * confirmation_prefix_words;

// One entry of a confirmation. `word` is its first word (type and id). A
// blocks entry also has the bitmap of all blocks of the message (bit i of byte
// j is block 8j + i; `bits` is a multiple of 8 bytes, the bits from the block
// count on are 0).
struct entry_view
{
    uint8_t type = 0;
    uint64_t id = 0;
    uint64_t word = 0;
    std::span<const std::byte> bits;
};

// Number of bytes of the bitmap of `count` blocks, padded to words.
constexpr size_t window_bytes(uint64_t count)
{
    return static_cast<size_t>((count + bits_per_word - 1) / bits_per_word * word_bytes);
}

// Reads the entry word at byte `offset` of a confirmation payload and checks
// its type and id. Returns 8, or 0 (and `why` set) when it is cut or illegal.
// For a blocks entry the bitmap follows; read it with parse_bitmap().
size_t parse_entry_word(std::span<const std::byte> payload, size_t offset, entry_view& out, malformed_reason& why);

// The bitmap of a blocks entry of a message of `blocks` blocks that starts at
// byte `offset` (after the entry word). Returns its length in bytes, or 0 (and
// `why` set) when it does not fit the payload or has bits set from `blocks` on.
size_t parse_bitmap(std::span<const std::byte> payload, size_t offset, uint64_t blocks, entry_view& out, malformed_reason& why);

// Appends the words of a blocks entry to `words`: the id word and the bitmap
// (`bits` is a multiple of 8 bytes).
void append_blocks_entry(std::vector<uint64_t>& words, uint64_t id, std::span<const std::byte> bits);

// How for_each_entry() ended.
enum class walk : uint8_t
{
    complete,        // every entry was visited
    unknown_message, // a blocks entry for a message the reader has no bitmap size for: the rest is not read
    malformed,       // a blocks entry whose bitmap does not fit or is not zero beyond the blocks
};

// Result of parsing one received datagram. For a data datagram `payload` is the
// message (a single-packet message) or the block (multipart; `h.size` is then
// the size of the whole message); for a confirmation `payload` is the whole
// confirmation payload (the watermark word, the incarnation word and the entries).
struct parsed
{
    pkt_class cls = pkt_class::malformed;
    malformed_reason why = malformed_reason::none;
    header h;
    std::span<const std::byte> payload;

    // Confirmation only.
    [[nodiscard]] uint64_t watermark() const;
    // The sender's incarnation, and the incarnation of the receiver's run it answers (0: none).
    [[nodiscard]] uint64_t incarnation() const;
    [[nodiscard]] uint64_t answers() const { return h.id; }

    // Closing notice only: the sender's incarnation, and the refused ids in order.
    [[nodiscard]] uint64_t closing_incarnation() const;
    template<class F>
    // NOLINTNEXTLINE(cppcoreguidelines-missing-std-forward): called once per entry, so never moved from
    void for_each_refused(F&& f) const
    {
        for (size_t off = closing_prefix_bytes; off + word_bytes <= payload.size(); off += word_bytes) {
            f(entry_id(get_u64(payload.subspan(off).first<word_bytes>())));
        }
    }
    // Calls f(const entry_view&) for every entry, in order. The length of a
    // blocks entry depends on the message: blocks_of(id) is the number of
    // blocks of message `id` (0: not known). The walk stops at the first blocks
    // entry it cannot size.
    template<class Blocks, class F>
    // NOLINTNEXTLINE(cppcoreguidelines-missing-std-forward): both are called once per entry, so never moved from
    walk for_each_entry(Blocks&& blocks_of, F&& f) const
    {
        size_t off = confirmation_prefix_bytes;
        entry_view v;
        malformed_reason entry_why = malformed_reason::none;
        while (off < payload.size()) {
            if (parse_entry_word(payload, off, v, entry_why) == 0) {
                return walk::malformed;
            }
            off += word_bytes;
            if (v.type == entry_refused) {
                return walk::malformed; // only a closing notice carries refused entries
            }
            if (v.type == entry_blocks) {
                const uint64_t blocks = blocks_of(v.id);
                if (blocks == 0) {
                    return walk::unknown_message;
                }
                const size_t n = parse_bitmap(payload, off, blocks, v, entry_why);
                if (n == 0) {
                    return walk::malformed;
                }
                off += n;
            }
            f(v);
        }
        return walk::complete;
    }
    // Calls f for the entries that are one word (received), in order.
    template<class F>
    // NOLINTNEXTLINE(cppcoreguidelines-missing-std-forward): handed to for_each_entry, which calls it repeatedly
    void for_each_word_entry(F&& f) const
    {
        for_each_entry([](uint64_t) { return uint64_t{ 0 }; }, f);
    }
};

// A multipart data datagram is well formed when the size of the message is
// larger than `block_size` (a message that fits is never sent as blocks), the
// block index is below ceil(size / block_size) and its payload (the datagram
// after the header) is block_size bytes, or for the last block the rest of the
// message.
//
// Validates and classifies `datagram` (`truncated` is true when the kernel cut
// it; `block_size` is the instance's). Nothing is read beyond the datagram. A datagram is
// well formed when: it covers the header; the declared size fits in the bytes
// received (not for a block, whose declared size is the whole message); the checksum matches (when `verify_checksum`); the
// flags are a legal combination (data: none, or the multipart flag alone; service: no data flags); a message that is not a
// block has block index 0 and a size of at least 1; data has a message id in 1..id_limit; a service datagram has block index
// 0. Its type is the confirmation or the closing notice; one of another type is `other` (not inspected further). A
// confirmation payload is a multiple of 8 bytes, at least two words, at most one block; its watermark word has no flags and
// is at most id_limit, its incarnation word is not 0 and has no bits above 56; every entry is of one of the entry types
// received and blocks and has an id in 1..id_limit (entries after the first blocks entry are read when its bitmap
// size is known: see for_each_entry). A closing notice is a multiple of 8 bytes, at least 8, at most one block; its
// incarnation word is not 0 and has no bits above 56; every word after it is an entry of the fourth type, refused, with an
// id in 1..id_limit.
parsed parse(std::span<const std::byte> datagram, bool truncated, bool verify_checksum, size_t block_size);

// A copy of `datagram` with its bit `bit` (bit i of byte j is bit 8j + i) flipped: the corruption a packet filter asks
// for, in either direction. `bit` is within the datagram.
inline buffer flip_bit(std::span<const std::byte> datagram, int64_t bit)
{
    buffer changed(datagram);
    const auto b = static_cast<uint64_t>(bit);
    changed.data()[b / bits_per_byte] ^= static_cast<std::byte>(1U << (b % bits_per_byte));
    return changed;
}

} // namespace mdp::wire
