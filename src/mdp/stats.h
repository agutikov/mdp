#pragma once

// Packet and byte counters.

#include <cstdint>

struct stats_t
{
    volatile uint64_t bps = 0;
    volatile uint64_t pps = 0;

    uint64_t last_pps = 0;
    uint64_t last_bps = 0;

    void consume(uint64_t packets, uint64_t bytes)
    {
        __atomic_fetch_add(&pps, packets, 0);
        __atomic_fetch_add(&bps, bytes, 0);
    }

    void print(const char* title, const char* tail);
};
