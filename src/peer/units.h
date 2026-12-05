#pragma once

// The units of time and of size that the peer's figures are written in.

#include <cstdint>

namespace peer {

inline constexpr int64_t ns_per_us = 1'000;
inline constexpr int64_t ns_per_ms = 1'000'000;
inline constexpr int64_t ns_per_s = 1'000'000'000;

// The same, and the sizes, for figures in floating point.
inline constexpr double ns_per_us_d = ns_per_us;
inline constexpr double ns_per_ms_d = ns_per_ms;
inline constexpr double ns_per_s_d = ns_per_s;
inline constexpr double kilo = 1000;
inline constexpr double kibi = 1024;
inline constexpr double bytes_per_gb = 1e9;
inline constexpr double bits_per_byte_d = 8;

inline constexpr uint64_t bytes_per_mib = uint64_t{ 1024 } * 1024;

} // namespace peer
