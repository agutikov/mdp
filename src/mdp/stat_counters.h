#pragma once

// Live counters: relaxed atomics, each written by one thread at a time (see add()), copied into
// the public structs (mdp/stats.h) by snapshot().

#include "mdp/stats.h"
#include "wire.h"

#include <atomic>
#include <cstdint>

namespace mdp {

struct atomic_counters
{
#define X(name, desc)                                                                                                          \
    std::atomic<uint64_t> name{ 0 }; // NOLINT(bugprone-macro-parentheses): the argument is a name being declared
    MDP_COUNTERS(X)
#undef X

    [[nodiscard]] counters load() const
    {
        counters c;
#define X(name, desc) c.name = name.load(std::memory_order_relaxed); // NOLINT(bugprone-macro-parentheses): a member's name
        MDP_COUNTERS(X)
#undef X
        return c;
    }
};

struct atomic_io_counters
{
#define X(name, desc)                                                                                                          \
    std::atomic<uint64_t> name{ 0 }; // NOLINT(bugprone-macro-parentheses): the argument is a name being declared
    MDP_IO_COUNTERS(X)
#undef X

    [[nodiscard]] io_counters load() const
    {
        io_counters c;
#define X(name, desc) c.name = name.load(std::memory_order_relaxed); // NOLINT(bugprone-macro-parentheses): a member's name
        MDP_IO_COUNTERS(X)
#undef X
        return c;
    }
};

// A counter whose writers take turns: all of them hold the instance's engine lock, or, for what receive() and the end
// of a stop count, the consumers' lock of the delivery queue. A load and a store, no read-modify-write.
inline void add(std::atomic<uint64_t>& counter, uint64_t n = 1)
{
    counter.store(counter.load(std::memory_order_relaxed) + n, std::memory_order_relaxed);
}

// A counter that threads write without a lock between them (peers_refused_mtu: connect() and the engine).
inline void add_unlocked(std::atomic<uint64_t>& counter, uint64_t n = 1)
{
    counter.fetch_add(n, std::memory_order_relaxed);
}

inline void count_tx(atomic_counters& c, wire::pkt_class cls, uint64_t bytes)
{
    // The totals are added last: a reader that sees a datagram in tx_packets
    // sees it in its class too (on the platforms the library targets).
    switch (cls) {
        case wire::pkt_class::data:
            add(c.tx_data_packets);
            add(c.tx_data_bytes, bytes);
            add(c.messages_sent);
            break;
        case wire::pkt_class::confirmation:
            add(c.tx_confirmation_packets);
            add(c.tx_confirmation_bytes, bytes);
            break;
        case wire::pkt_class::heartbeat:
            add(c.tx_heartbeat_packets);
            add(c.tx_heartbeat_bytes, bytes);
            break;
        case wire::pkt_class::closing:
            add(c.tx_closing_packets);
            add(c.tx_closing_bytes, bytes);
            break;
        default:
            break;
    }
    add(c.tx_bytes, bytes);
    add(c.tx_packets);
}

inline void count_rx(atomic_counters& c, wire::pkt_class cls, wire::malformed_reason why, uint64_t bytes)
{
    switch (cls) {
        case wire::pkt_class::data:
            add(c.rx_data_packets);
            add(c.rx_data_bytes, bytes);
            add(c.messages_received);
            break;
        case wire::pkt_class::confirmation:
            add(c.rx_confirmation_packets);
            add(c.rx_confirmation_bytes, bytes);
            break;
        case wire::pkt_class::heartbeat:
            add(c.rx_heartbeat_packets);
            add(c.rx_heartbeat_bytes, bytes);
            break;
        case wire::pkt_class::closing:
            add(c.rx_closing_packets);
            add(c.rx_closing_bytes, bytes);
            break;
        case wire::pkt_class::other:
            add(c.rx_other_packets);
            add(c.rx_other_bytes, bytes);
            break;
        case wire::pkt_class::malformed:
            add(c.rx_malformed_packets);
            add(c.rx_malformed_bytes, bytes);
            switch (why) {
                case wire::malformed_reason::short_header:
                    add(c.malformed_short_header);
                    break;
                case wire::malformed_reason::size_exceeds_datagram:
                    add(c.malformed_size_exceeds_datagram);
                    break;
                case wire::malformed_reason::confirmation_size:
                    add(c.malformed_confirmation_size);
                    break;
                case wire::malformed_reason::flags:
                    add(c.malformed_flags);
                    break;
                case wire::malformed_reason::checksum:
                    add(c.malformed_checksum);
                    break;
                case wire::malformed_reason::id:
                    add(c.malformed_id);
                    break;
                case wire::malformed_reason::empty_message:
                    add(c.malformed_empty_message);
                    break;
                case wire::malformed_reason::block:
                    add(c.malformed_block);
                    break;
                case wire::malformed_reason::none:
                    break;
            }
            break;
    }
    add(c.rx_bytes, bytes);
    add(c.rx_packets);
}

} // namespace mdp
