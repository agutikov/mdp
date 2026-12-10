// The application protocol of the blockfile example (../README.md): a server keeps a file mapped into memory, a client
// reads and writes blocks of 4 KiB of it.
//
// Every message is one datagram. The header is 16 bytes, little-endian:
//
//   u8 type, u8 status, u16 count, u32 zero, u64 arg
//
//   info        client -> server   arg 0
//   info_reply  server -> client   arg: blocks of the file                    16 bytes
//   read        client -> server   arg: block                                 16 bytes
//   write       client -> server   arg: block, then the block                 16 + 4096 bytes
//   read_data   server -> client   arg: message id of the read, then the      16 + 4096 bytes (16 when status is
//                                  block                                      not ok)
//   written     server -> client   arg 0, then `count` message ids of writes  16 + 8 * count bytes
//
// There is no ordering: a read may return what a later write put there, or miss an earlier one. `written` says the
// block was copied into the mapping, not that it is on a drive.
#pragma once

#include "mdp/config.h"

#include <bit>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <optional>
#include <span>

namespace blockfile {

inline constexpr size_t block_bytes = 4096;
inline constexpr size_t header_bytes = 16;
inline constexpr size_t max_message = header_bytes + block_bytes;
inline constexpr size_t id_bytes = sizeof(uint64_t);
inline constexpr size_t max_ids = block_bytes / id_bytes; // in one `written`

enum class type : uint8_t
{
    info = 1,
    info_reply,
    read,
    write,
    read_data,
    written,
};

enum class status : uint8_t
{
    ok = 0,
    out_of_range, // the block is past the end of the file
    not_owner,    // the file belongs to another client
};

struct header
{
    type kind = type::info;
    status result = status::ok;
    uint16_t count = 0;
    uint64_t arg = 0;
};

// An unsigned number of any width at `at`, little-endian (one load or store on a little-endian machine).
template<typename T>
inline void store(std::byte* at, T value)
{
    if constexpr (std::endian::native == std::endian::big) {
        value = std::byteswap(value);
    }
    std::memcpy(at, &value, sizeof value);
}

template<typename T>
inline T load(const std::byte* at)
{
    T value;
    std::memcpy(&value, at, sizeof value);
    if constexpr (std::endian::native == std::endian::big) {
        value = std::byteswap(value);
    }
    return value;
}

// Writes the header into the first header_bytes of `message`.
inline void encode(std::byte* message, const header& h)
{
    store<uint8_t>(message, static_cast<uint8_t>(h.kind));
    store<uint8_t>(message + 1, static_cast<uint8_t>(h.result));
    store<uint16_t>(message + 2, h.count);
    store<uint32_t>(message + 4, 0);
    store<uint64_t>(message + 8, h.arg);
}

// The header of a message whose length is the one its type, status and count ask for; nothing otherwise. The one place
// a message is checked: what it returns can be used without looking at the length again.
inline std::optional<header> decode(std::span<const std::byte> message)
{
    if (message.size() < header_bytes) {
        return std::nullopt;
    }
    const uint64_t kind = load<uint8_t>(message.data());
    const uint64_t result = load<uint8_t>(message.data() + 1);
    if (kind < static_cast<uint64_t>(type::info) || kind > static_cast<uint64_t>(type::written) ||
        result > static_cast<uint64_t>(status::not_owner)) {
        return std::nullopt;
    }
    header h{ .kind = static_cast<type>(kind),
              .result = static_cast<status>(result),
              .count = load<uint16_t>(message.data() + 2),
              .arg = load<uint64_t>(message.data() + 8) };
    size_t length = header_bytes;
    if (h.kind == type::write || (h.kind == type::read_data && h.result == status::ok)) {
        length += block_bytes;
    } else if (h.kind == type::written) {
        if (h.count > max_ids) {
            return std::nullopt;
        }
        length += h.count * id_bytes;
    }
    if (message.size() != length) {
        return std::nullopt;
    }
    return h;
}

// What both ends configure. A block and its header do not fit a 4 KiB datagram payload, so the block size is 8 KiB, which
// needs an MTU of at least max_datagram_on_wire(8K) = 8240 bytes (loopback has 65536; Ethernet needs jumbo frames).
// max_message_size keeps every message of this protocol within one datagram.
inline void configure(mdp::config& cfg)
{
    cfg.block_size = mdp::block_size_large;
    cfg.max_message_size = max_message;
}

inline constexpr const char* mtu_hint = "blockfile needs an MTU of at least 8240 (loopback, jumbo frames)";

} // namespace blockfile
