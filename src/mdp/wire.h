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
// A data datagram has flags 0. A service datagram has the service flag; the
// only service type is the confirmation: its payload is the sender's watermark
// word followed by zero or more entry words. An entry word has its type in the
// top byte and a message id in the low 56 bits.

#include "mdp/buffer.h"

#include <cstddef>
#include <cstdint>
#include <span>
#include <sys/uio.h>
#include <vector>

namespace mdp::wire {

constexpr size_t header_size = 20;

constexpr uint8_t flag_service = 0x80;
constexpr uint8_t flag_multipart = 0x20;
constexpr uint8_t flag_cancelled = 0x10;
constexpr uint8_t flag_service_type_mask = 0x0F;
constexpr uint8_t service_confirmation = 0x01;

// Entry types of a confirmation: the datagram carrying the message was
// received; the application took the message.
constexpr uint8_t entry_received = 0x40;
constexpr uint8_t entry_delivered = 0x08;

constexpr uint64_t id_mask = (1ull << 56) - 1;
// Ids above this are not produced and not accepted (see the id space notes).
constexpr uint64_t id_limit = 1ull << 53;

// Largest datagram the receiver reads, header included.
constexpr size_t max_datagram = 2048;
// Largest payload of a datagram the library sends.
constexpr size_t max_payload = 1024;
// Entries in one confirmation datagram of the largest size (one word is the watermark).
constexpr size_t max_entries = max_payload / 8 - 1;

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

// Result of parsing one received datagram. For a data datagram `payload` is the
// message; for a confirmation `payload` is the whole confirmation payload (the
// watermark word and the entries), whose words are read with `word()`.
struct parsed
{
    pkt_class cls = pkt_class::malformed;
    malformed_reason why = malformed_reason::none;
    header h;
    std::span<const std::byte> payload;

    // Confirmation only.
    uint64_t watermark() const;
    size_t entry_count() const { return payload.size() / 8 - 1; }
    uint64_t entry(size_t i) const;
};

// Validates and classifies `datagram` (`len` = its length; `truncated` is true
// when the kernel cut it). Nothing is read beyond the datagram. A datagram is
// well formed when: it covers the header; the declared size fits in the bytes
// received; the checksum matches (when `verify_checksum`); the flags are a
// legal combination (data: none; service: the confirmation type only, no data
// flags); a data message has a size of at least 1 and a message id in
// 1..id_limit; a confirmation payload is a multiple of 8 bytes, at least one
// word; its watermark word has no flags and is at most id_limit; every entry
// has exactly one of the two entry types and an id in 1..id_limit. A service
// datagram of another type is `other` (not inspected further).
parsed parse(std::span<const std::byte> datagram, bool truncated, bool verify_checksum);

} // namespace mdp::wire

// One datagram of the sender: iovecs of the serialized header and the payload.
struct mdp_iovecs
{
    iovec header_iovec;
    iovec payload_iovec;
};

static_assert(sizeof(mdp_iovecs) == 2 * sizeof(iovec), "mdp_iovecs has no padding");
