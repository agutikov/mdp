#pragma once

// Protocol buffer sizes (timings are in the configuration).

constexpr int CONFIRMATION_BATCH_SIZE = 1270;

constexpr int MTU_SIZE = (2048 - 64 * 2);
constexpr int MAX_MSG = 1024;
