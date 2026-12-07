#pragma once

// Free lists of payload storage by size (config::payload_pool_bytes): blocks of a power of two from 64 bytes to 1 MiB, kept
// when a buffer lets them go and handed out again. One set for the process, because a delivered mdp::buffer outlives its
// context and is released by whatever thread of the application holds it. A thread keeps a few blocks of each size and moves
// them to and from the shared lists in batches: a payload is usually released by another thread than the one that took it. A
// shared list holds at most the bound set by pool_keep(); beyond that a released block goes back to the heap.

#include "mdp/buffer.h"

#include <cstddef>
#include <span>

namespace mdp {

inline constexpr size_t pool_smallest_block = 64;
inline constexpr size_t pool_largest_block = size_t{ 1 } << 20U; // a larger buffer comes from the heap

// Raises the bound of the shared lists to `bytes_per_size` (the largest asked for holds).
void pool_keep(size_t bytes_per_size);

// A buffer holding a copy of `bytes`, its storage from the free list of its size.
[[nodiscard]] buffer pooled_copy(std::span<const std::byte> bytes);

// Bytes of the blocks the shared list of the size that holds `size` keeps now (tests).
[[nodiscard]] size_t pool_free_bytes(size_t size);

} // namespace mdp
