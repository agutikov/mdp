#pragma once

// The once-a-second state of mdp_peer, printed from a statistics snapshot:
// packet rates since the previous call, then one line per peer.

#include "mdp/stats.h"
#include "units.h"

#include <cstdint>
#include <cstdio>

class state_printer
{
public:
    void print(const mdp::stats& s)
    {
        print_rate("send", s.counters.tx_packets, s.counters.tx_bytes, last_[0], ";  ");
        print_rate("rcvd", s.counters.rx_packets, s.counters.rx_bytes, last_[1], ";  ");
        print_rate("data", s.counters.rx_data_packets, s.counters.rx_data_bytes, last_[2], "\n");
        for (const auto& p : s.peers) {
            printf("peer %lu %s: ccmid=%lu pccmid=%lu\n", p.id, p.address.c_str(), p.ccmid, p.pccmid);
        }
        printf("\n");
    }

private:
    struct last
    {
        uint64_t pps = 0;
        uint64_t bps = 0;
    };

    static void print_rate(const char* title, uint64_t pps, uint64_t bps, last& prev, const char* tail)
    {
        double delta_pps = pps - prev.pps;
        double delta_bps = bps - prev.bps;
        prev.pps = pps;
        prev.bps = bps;

        printf("%s: %7.6fM pps %7.3fMiB/s, %8lu %7.3fGiB%s",
               title,
               delta_pps / peer::kilo / peer::kilo,
               delta_bps / peer::kibi / peer::kibi,
               pps,
               bps / peer::kibi / peer::kibi / peer::kibi,
               tail);
    }

    last last_[3];
};
