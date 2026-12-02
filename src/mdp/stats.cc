#include "stats.h"

#include <cstdio>

void stats_t::print(const char* title, const char* tail)
{
    uint64_t now_pps = 0, now_bps = 0;
    now_pps += __atomic_load_n(&pps, 0);
    now_bps += __atomic_load_n(&bps, 0);

    double delta_pps = now_pps - last_pps;
    double delta_bps = now_bps - last_bps;
    last_pps = now_pps;
    last_bps = now_bps;

    printf("%s: %7.6fM pps %7.3fMiB/s, %8lu %7.3fGiB%s",
           title,
           delta_pps / 1000.0 / 1000.0,
           delta_bps / 1024.0 / 1024.0,
           pps,
           bps / 1024.0 / 1024.0 / 1024.0,
           tail);
}
