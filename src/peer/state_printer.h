#pragma once

// The once-a-second state of mdp_peer, printed from a statistics snapshot:
// packet rates since the previous call, then one line per peer.

#include "mdp/stats.h"
#include "say.h"
#include "units.h"

#include <array>
#include <cstdint>
#include <cstdio>

namespace peer {

class state_printer
{
public:
    void print(const mdp::stats& s)
    {
        print_rate("send", s.counters.tx_packets, s.counters.tx_bytes, last_[0], ";  ");
        print_rate("rcvd", s.counters.rx_packets, s.counters.rx_bytes, last_[1], ";  ");
        print_rate("data", s.counters.rx_data_packets, s.counters.rx_data_bytes, last_[2], "\n");
        for (const auto& p : s.peers) {
            say(stdout, "peer {} {}: ccmid={} pccmid={}\n", p.id, p.address, p.ccmid, p.pccmid);
        }
        say(stdout, "\n");
    }

private:
    struct last
    {
        uint64_t pps = 0;
        uint64_t bps = 0;
    };

    static void print_rate(const char* title, uint64_t pps, uint64_t bps, last& prev, const char* tail)
    {
        const auto delta_pps = static_cast<double>(pps - prev.pps);
        const auto delta_bps = static_cast<double>(bps - prev.bps);
        prev.pps = pps;
        prev.bps = bps;

        say(stdout,
            "{}: {:7.6f}M pps {:7.3f}MiB/s, {:8} {:7.3f}GiB{}",
            title,
            delta_pps / kilo / kilo,
            delta_bps / kibi / kibi,
            pps,
            static_cast<double>(bps) / kibi / kibi / kibi,
            tail);
    }

    std::array<last, 3> last_{}; // sent, received, data received
};

} // namespace peer
