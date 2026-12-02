#pragma once

// Protocol timings and buffer sizes.

#include <chrono>

using namespace std::chrono_literals;

// Forget about peer after heartbeat timeout
inline constexpr auto heartbeat_timeout = 10s;

inline constexpr auto heartbeat_period = 100ms;

constexpr int CONFIRMATION_BATCH_SIZE = 1270;

constexpr int MTU_SIZE = (2048 - 64 * 2);
constexpr int MAX_MSG = 1024;
