#pragma once

// The one place the library copies the bytes of a payload. Each copy is counted, by kind, in a counter its caller names
// (statistics `copies`), so that the count is the count of what the library did: `tools/check_payload_copies.py` fails on any
// other copy of payload bytes in src/mdp (the lines it allows are listed there with their reasons).
//
//   in          send(): the message into a slot or into the blocks claimed for it; the sending side
//   placed      the engine: a datagram's payload from its receive slot into a block or a delivery block
//   out         receive(): the message into the buffer it returns
//   linearized  linearize(): the message into the application's memory
//
// A counter is written by one thread at a time, as add() says (stat_counters.h); `copy_payload_shared` is for the counter
// that threads write without a lock between them.

#include "stat_counters.h"

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <span>

namespace mdp {

inline void copy_payload(std::atomic<uint64_t>& counter, std::span<const std::byte> from, std::byte* to)
{
    if (!from.empty()) {
        std::memcpy(to, from.data(), from.size());
        add(counter, from.size());
    }
}

inline void copy_payload_shared(std::atomic<uint64_t>& counter, std::span<const std::byte> from, std::byte* to)
{
    if (!from.empty()) {
        std::memcpy(to, from.data(), from.size());
        add_unlocked(counter, from.size());
    }
}

} // namespace mdp
