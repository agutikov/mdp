#pragma once

// The test payload of mdp_peer (not part of the protocol): every message the
// peer sends starts with this header and, when verification is on, carries a
// deterministic fill and a checksum. Layout and meaning: docs/peer.md.

#include <cstddef>
#include <cstdint>
#include <span>

namespace peer::payload {

inline constexpr uint64_t magic = 0x3152455045504d44ULL; // "MDPEPER1", little endian

// Where the fields of the header start (bytes); each is little endian.
inline constexpr size_t offset_magic = 0;
inline constexpr size_t offset_kind = 8;
inline constexpr size_t offset_src = 12;
inline constexpr size_t offset_seq = 16;
inline constexpr size_t offset_send_ts = 24;
inline constexpr size_t offset_ref_seq = 32;
inline constexpr size_t offset_ref_ts = 40;
inline constexpr size_t offset_size = 48;
inline constexpr size_t offset_crc = 52;
inline constexpr size_t word32_bytes = 4;
inline constexpr size_t word64_bytes = 8;
inline constexpr size_t header_size = offset_crc + word32_bytes;

// NOLINTNEXTLINE(performance-enum-size): the four bytes of the field, so that no other value of them reads as a kind
enum class kind : uint32_t
{
    data = 1,     // a message of the load (patterns uni and bi)
    request = 2,  // a message of the load that is answered (pattern reqresp)
    response = 3, // the answer to a request
    eos = 4,      // end of stream: ref_seq is the number of data/request messages sent to the receiver
};

struct header
{
    uint64_t magic = payload::magic;
    kind k = kind::data;
    uint32_t src = 0;     // the sender's source number (--id)
    uint64_t seq = 0;     // 1, 2, 3 ... per (sender, receiver, stream); responses count separately; 0 for eos
    uint64_t send_ts = 0; // steady clock, nanoseconds, when the message was built
    uint64_t ref_seq = 0; // response: seq of the request; eos: number of messages sent
    uint64_t ref_ts = 0;  // response: send_ts of the request
    uint32_t size = 0;    // the whole payload size
    uint32_t crc = 0;     // CRC-32 of the whole payload with this field as zero (0 when verification is off)
};

// CRC-32 (IEEE, as in zlib) of `data` continuing `crc` (start with 0).
uint32_t crc32(uint32_t crc, std::span<const std::byte> data);

// Writes the header, the fill (when `verify`) and the checksum into `out`
// (header.size is set to out.size()). out.size() must be at least header_size.
void build(std::span<std::byte> out, header h, bool verify);

enum class problem : uint8_t
{
    none,
    too_short,
    bad_magic,
    bad_kind,
    bad_size,
    bad_crc,
    bad_fill,
};

// Parses and, when `verify`, checks size, checksum and fill. `h` is filled when
// the header could be read (problem other than too_short / bad_magic).
problem check(std::span<const std::byte> in, bool verify, header& h);

} // namespace peer::payload
