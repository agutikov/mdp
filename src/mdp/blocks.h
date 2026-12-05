#pragma once

// Block arithmetic: how a message larger than one datagram is cut.
//
// `p` is the block size of the instance (config::block_size): the payload of a
// full datagram. A message of `n` bytes with n <= p is one datagram. A larger
// message is ceil(n / p) blocks; block b carries message bytes
// [b*p, min((b+1)*p, n)). Every block but the last carries exactly p bytes; the
// last carries the rest and is not padded: the receiver derives its length
// from `n`.

#include "wire.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <span>

namespace mdp::blocks {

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

// Bytes of the message carried by block b (0 beyond the last block): the
// payload of that block's datagram.
constexpr uint64_t block_length(uint64_t n, uint64_t p, uint64_t b)
{
    const uint64_t off = b * p;
    return off >= n ? 0 : std::min(p, n - off);
}

// Bitmap helpers: bit i of byte j is block 8j + i of the message.
inline bool bit_get(std::span<const std::byte> bits, uint64_t i)
{
    return ((std::to_integer<unsigned>(bits[i / wire::bits_per_byte]) >> (i % wire::bits_per_byte)) & 1U) != 0;
}
inline void bit_set(std::span<std::byte> bits, uint64_t i)
{
    bits[i / wire::bits_per_byte] |= static_cast<std::byte>(1U << (i % wire::bits_per_byte));
}
inline void bit_clear(std::span<std::byte> bits, uint64_t i)
{
    bits[i / wire::bits_per_byte] &= static_cast<std::byte>(~(1U << (i % wire::bits_per_byte)));
}

} // namespace mdp::blocks
