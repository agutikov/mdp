// What a message of the stream holds with --check, apart from its number in the first 8 bytes: word i (8 bytes, little-endian
// on the machine that writes it, which is also the one that reads it) is the number times an odd constant plus i. A word
// out of place, a message cut short and one that is not the number's all fail the comparison.
#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <span>

namespace stream {

inline uint64_t word(uint64_t number, size_t i)
{
    return number * 0x9e3779b97f4a7c15ULL + i;
}

// Writes `bytes` (a multiple of 8) of the message `number` at `at`.
inline void fill(std::byte* at, size_t bytes, uint64_t number)
{
    for (size_t i = 0; i < bytes / sizeof(uint64_t); i++) {
        const uint64_t w = i == 0 ? number : word(number, i);
        std::memcpy(at + i * sizeof w, &w, sizeof w);
    }
}

// The number a message begins with; the message must be at least 8 bytes.
inline uint64_t number_of(std::span<const std::byte> message)
{
    uint64_t number = 0;
    std::memcpy(&number, message.data(), sizeof number);
    return number;
}

// Whether every word of `message` is what fill() writes for `number`.
inline bool matches(std::span<const std::byte> message, uint64_t number)
{
    if (message.size() % sizeof(uint64_t) != 0) {
        return false;
    }
    for (size_t i = 1; i < message.size() / sizeof(uint64_t); i++) {
        uint64_t w = 0;
        std::memcpy(&w, message.data() + i * sizeof w, sizeof w);
        if (w != word(number, i)) {
            return false;
        }
    }
    return true;
}

} // namespace stream
