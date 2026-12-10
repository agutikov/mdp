// What the client writes into the blocks, and what it expects to read back (boilerplate, no MDP call): every 8-byte word of
// block n is the same, `pattern(n)`, once written; a block never written is zeros. A block with two kinds of word, or the
// wrong one, is a block the file or the library got wrong.
#pragma once

#include "protocol.h"

#include <cstddef>
#include <cstdint>
#include <span>

namespace blockfile {

// What every 8-byte word of block `n` holds once written; never 0.
inline uint64_t pattern(uint64_t n)
{
    return (n + 1) * 0x9e3779b97f4a7c15ULL;
}

// A block of every word the same.
inline void fill(std::byte* block, uint64_t word)
{
    for (size_t at = 0; at < block_bytes; at += sizeof word) {
        store<uint64_t>(block + at, word);
    }
}

// Whether `data`, a block that was read, holds what the client writes to block `block` or zeros; `zeros` is set when it holds
// zeros (never written).
inline bool plausible(uint64_t block, std::span<const std::byte> data, bool& zeros)
{
    const uint64_t first = load<uint64_t>(data.data());
    bool same = first == 0 || first == pattern(block);
    for (size_t at = 8; same && at < data.size(); at += 8) {
        same = load<uint64_t>(data.data() + at) == first;
    }
    zeros = same && first == 0;
    return same;
}

} // namespace blockfile
