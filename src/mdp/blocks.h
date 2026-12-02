#pragma once

// Block arithmetic: how a message larger than one datagram is cut.
//
// `p` is the payload of a datagram (max_packet_size less the header). A message
// of `n` bytes with n <= p is one datagram. A larger message is
// ceil(n / p) blocks; block b carries message bytes [b*p, min((b+1)*p, n)) and
// every block is sent with exactly p payload bytes (the last one padded with
// zeros), so that a receiver learns p from any block.

#include "wire.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <span>

namespace mdp::blocks {

// Datagram payload for a given max_packet_size.
constexpr uint64_t payload_size(uint64_t max_packet_size)
{
    return max_packet_size > wire::header_size ? max_packet_size - wire::header_size : 0;
}

// Number of datagrams of a message of n bytes (0 for n == 0: not a message).
constexpr uint64_t block_count(uint64_t n, uint64_t p)
{
    return (n == 0 || p == 0) ? 0 : (n + p - 1) / p;
}

// A message that does not fit one datagram.
constexpr bool is_multipart(uint64_t n, uint64_t p)
{
    return n > p;
}

constexpr uint64_t block_offset(uint64_t b, uint64_t p)
{
    return b * p;
}

// Bytes of the message carried by block b (0 beyond the last block); the
// datagram payload is p bytes regardless.
constexpr uint64_t block_length(uint64_t n, uint64_t p, uint64_t b)
{
    uint64_t off = b * p;
    return off >= n ? 0 : std::min(p, n - off);
}

// Bitmap helpers: bit i of byte j is block 8j + i of the window.
inline bool bit_get(std::span<const std::byte> bits, uint64_t i)
{
    return (static_cast<uint8_t>(bits[i / 8]) >> (i % 8)) & 1u;
}
inline void bit_set(std::span<std::byte> bits, uint64_t i)
{
    bits[i / 8] |= static_cast<std::byte>(1u << (i % 8));
}
inline void bit_clear(std::span<std::byte> bits, uint64_t i)
{
    bits[i / 8] &= static_cast<std::byte>(~(1u << (i % 8)));
}

} // namespace mdp::blocks
