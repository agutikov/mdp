#pragma once

// Wire format: the one place that serializes and parses datagrams.
//
// A datagram is a 20-byte header followed by `msg_size` payload bytes. All
// multi-byte fields are in network byte order:
//
//   bytes  0..7   flags (top byte) and message id (low 56 bits)
//   bytes  8..11  msg_size: payload bytes that follow the header
//   bytes 12..15  block sequence number (0 for single-packet messages)
//   bytes 16..19  crc32 of bytes 0..15 followed by the payload; 0 when the
//                 sender computes no checksum
//
// A data datagram has flags 0 (a message that fits one datagram) or the
// multipart flag (one block of a larger message: `msg_size` is then the size of
// the whole message, `block` the index of the block, and the payload is the
// rest of the datagram: every block of a message has the same length, the
// last one padded with zeros; see blocks.h). A service datagram has the
// service flag; the only service type is the confirmation: its payload is the
// sender's watermark word followed by zero or more entries. An entry starts
// with a word that has its type in the top byte and a message id in the low 56
// bits; the blocks entry continues with a word (first block, count) and the
// bitmap of the blocks present.

#include "mdp/buffer.h"
#include "mdp/config.h"

#include <cstddef>
#include <cstdint>
#include <span>
#include <sys/uio.h>
#include <vector>

namespace mdp::wire {

constexpr size_t header_size = datagram_header_size;

constexpr uint8_t flag_service = 0x80;
constexpr uint8_t flag_multipart = 0x20;
constexpr uint8_t flag_cancelled = 0x10;
constexpr uint8_t flag_service_type_mask = 0x0F;
constexpr uint8_t service_confirmation = 0x01;

// Entry types of a confirmation: the message (all of it) was received; the
// application took the message; some blocks of a multi-block message were
// received (a window of its bitmap follows).
constexpr uint8_t entry_received = 0x40;
constexpr uint8_t entry_delivered = 0x08;
constexpr uint8_t entry_blocks = 0x20;

constexpr uint64_t id_mask = (1ull << 56) - 1;
// Ids above this are not produced and not accepted (see the id space notes).
constexpr uint64_t id_limit = 1ull << 53;

// Largest payload of an IPv4 UDP datagram (the limit of max_packet_size).
constexpr size_t max_udp_payload = 65507;

struct header
{
    uint8_t flags = 0;
    uint64_t id = 0;
    uint32_t size = 0;
    uint32_t block = 0;
    uint32_t crc = 0;
};

// Class of a datagram (see mdp/stats.h) and why a malformed one is.
enum class pkt_class
{
    data,
    confirmation,
    heartbeat,
    other,
    malformed,
};

enum class malformed_reason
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

uint64_t get_u64(std::span<const std::byte, 8> in);
uint32_t get_u32(std::span<const std::byte, 4> in);
void put_u64(std::span<std::byte, 8> out, uint64_t v);
void put_u32(std::span<std::byte, 4> out, uint32_t v);

// Writes the 20 header bytes of `h` (h.crc as given).
void encode_header(const header& h, std::span<std::byte, header_size> out);
header decode_header(std::span<const std::byte, header_size> in);

// CRC-32 (IEEE 802.3, as zlib) of the concatenation of `a` and `b`.
uint32_t crc32(std::span<const std::byte> a, std::span<const std::byte> b = {});

// Checksum of a datagram: header bytes 0..15 and the payload.
uint32_t checksum(std::span<const std::byte, header_size> header_bytes, std::span<const std::byte> payload);

// Stores the checksum of (header_bytes, payload) into the header's crc field,
// or 0 when `enabled` is false.
void seal(std::span<std::byte, header_size> header_bytes, std::span<const std::byte> payload, bool enabled);

// An entry word: type in the top byte, id below.
constexpr uint64_t make_entry(uint8_t type, uint64_t id)
{
    return (static_cast<uint64_t>(type) << 56) | (id & id_mask);
}
constexpr uint8_t entry_type(uint64_t word)
{
    return static_cast<uint8_t>(word >> 56);
}
constexpr uint64_t entry_id(uint64_t word)
{
    return word & id_mask;
}

// Serializes a confirmation payload: watermark then entries (big-endian).
// `out` must hold 8 * (1 + entries.size()) bytes.
void encode_confirmation(std::span<std::byte> out, uint64_t watermark, std::span<const uint64_t> entries);

// One entry of a confirmation. `word` is its first word (type and id). A
// blocks entry also has the window: blocks first .. first + count - 1 and their
// bitmap (bit i of byte j is block first + 8j + i; `bits` is a multiple of 8
// bytes, the bits from `count` on are 0).
struct entry_view
{
    uint8_t type = 0;
    uint64_t id = 0;
    uint64_t word = 0;
    uint32_t first = 0;
    uint32_t count = 0;
    std::span<const std::byte> bits;
};

// Number of bytes of the bitmap of a window of `count` blocks, padded to words.
constexpr size_t window_bytes(uint64_t count)
{
    return static_cast<size_t>((count + 63) / 64 * 8);
}

// Reads the entry that starts at byte `offset` of a confirmation payload.
// Returns its length in bytes, or 0 (and `why` set) when it is malformed or cut.
size_t parse_entry(std::span<const std::byte> payload, size_t offset, entry_view& out, malformed_reason& why);

// Appends the words of a blocks entry to `words`: the two header words and the
// bitmap (`bits` is window_bytes(count) bytes long).
void append_blocks_entry(std::vector<uint64_t>& words,
                         uint64_t id,
                         uint32_t first,
                         uint32_t count,
                         std::span<const std::byte> bits);

// Result of parsing one received datagram. For a data datagram `payload` is the
// message (a single-packet message) or the block (multipart; `h.size` is then
// the size of the whole message); for a confirmation `payload` is the whole
// confirmation payload (the watermark word and the entries).
struct parsed
{
    pkt_class cls = pkt_class::malformed;
    malformed_reason why = malformed_reason::none;
    header h;
    std::span<const std::byte> payload;

    // Confirmation only.
    uint64_t watermark() const;
    size_t entry_count() const;
    // The first word of the i-th entry.
    uint64_t entry(size_t i) const;
    // Calls f(const entry_view&) for every entry, in order.
    template<class F>
    void for_each_entry(F&& f) const
    {
        size_t off = 8;
        entry_view v;
        malformed_reason why;
        while (off < payload.size()) {
            size_t n = parse_entry(payload, off, v, why);
            if (n == 0) {
                return;
            }
            f(v);
            off += n;
        }
    }
};

// A multipart data datagram is well formed when its payload (the datagram after
// the header) is not empty, the size of the message is larger than that payload
// (a message that fits is never sent as blocks) and the block index is below
// ceil(size / payload). A blocks entry has a count of at least 1, a window
// inside 32 bits, the whole bitmap inside the datagram and zero bits from `count` on.
//
// Validates and classifies `datagram` (`len` = its length; `truncated` is true
// when the kernel cut it). Nothing is read beyond the datagram. A datagram is
// well formed when: it covers the header; the declared size fits in the bytes
// received (not for a block, whose declared size is the whole message); the checksum matches (when `verify_checksum`); the
// flags are a legal combination (data: none; service: the confirmation type only, no data flags); a data message has a size of
// at least 1 and a message id in 1..id_limit; a confirmation payload is a multiple of 8 bytes, at least one word; its watermark
// word has no flags and is at most id_limit; every entry is of one of the three entry types and has an id in 1..id_limit. A
// service datagram of another type is `other` (not inspected further).
parsed parse(std::span<const std::byte> datagram, bool truncated, bool verify_checksum);

} // namespace mdp::wire

// One datagram of the sender: iovecs of the serialized header and the payload.
struct mdp_iovecs
{
    iovec header_iovec;
    iovec payload_iovec;
};

static_assert(sizeof(mdp_iovecs) == 2 * sizeof(iovec), "mdp_iovecs has no padding");
