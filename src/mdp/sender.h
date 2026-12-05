#pragma once

// Sender: packet preparation and the sendmmsg loop.

#include "mdp/buffer.h"
#include "mdp/context.h"
#include "stat_counters.h"
#include "wire.h"

#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <deque>
#include <map>
#include <memory>
#include <sys/socket.h>
#include <sys/uio.h>
#include <vector>

namespace mdp {

struct mdp_peer;

// One datagram of the sender: iovecs of the serialized header and the payload.
struct mdp_iovecs
{
    iovec header_iovec;
    iovec payload_iovec;
};

static_assert(sizeof(mdp_iovecs) == 2 * sizeof(iovec), "mdp_iovecs has no padding");

// Class, owning peer and the number of retransmitted confirmation entries of a
// prepared datagram.
struct tx_tag
{
    wire::pkt_class cls = wire::pkt_class::data;
    mdp_peer* peer = nullptr; // the datagram's peer: never null in a prepared datagram
    uint32_t retransmitted_entries = 0;
    bool retransmission = false; // a data datagram sent again
    bool block = false;          // a block of a message larger than one datagram
};

struct sender_state
{
    static constexpr size_t closing_datagrams_per_peer = 4;     // closing notices for one peer in one round
    static constexpr size_t entry_datagrams_per_peer = 32;      // datagrams of confirmation entries for one peer in one round
    static constexpr size_t data_datagrams_per_peer = 32;       // data datagrams for one peer in one round
    static constexpr std::chrono::milliseconds idle_sleep{ 1 }; // the wait of a round with nothing to send
    static constexpr std::chrono::milliseconds eviction_period{ 100 }; // between two looks for idle peers

    const size_t datagram_slots; // datagrams prepared in one round, at most (config::send_slots)
    size_t msg_count = 0;        // datagrams prepared in this round
    std::vector<struct mmsghdr> messages;

    // Payload of a full datagram (block_size).
    size_t payload_max_size;

    // Scratch space for one whole datagram (the packet filter reads datagrams).
    buffer scratch;

    // Per datagram slot: its serialized header and its payload area.
    buffer header_store;
    buffer payload_store;
    std::vector<mdp_iovecs> iovecs;

    // What each prepared datagram is, for the counters when it is sent.
    std::vector<tx_tag> tags;

    // The datagrams of this round that are sent (the prepared ones minus those a
    // packet filter dropped or held back, plus delayed ones that are due).
    std::vector<struct mmsghdr> batch;
    std::vector<tx_tag> batch_tags;

    // Datagrams a packet filter holds back, by release time; and the ones
    // released this round (their addresses and storage are used by `batch`).
    struct held_datagram
    {
        std::shared_ptr<mdp_peer> peer;
        tx_tag tag;
        buffer datagram;
    };
    std::multimap<std::chrono::steady_clock::time_point, held_datagram> held;
    std::deque<held_datagram> released;

    std::chrono::steady_clock::time_point next_eviction_check;

    size_t msg_confirms_capacity; // words of entries that a confirmation datagram holds

    std::span<std::byte, wire::header_size> header_of(size_t i)
    {
        return std::span<std::byte, wire::header_size>(header_store.data() + (i * wire::header_size), wire::header_size);
    }
    std::span<std::byte> payload_area(size_t i) { return payload_store.span().subspan(i * payload_max_size, payload_max_size); }

    sender_state(const sender_state&) = delete;
    sender_state& operator=(const sender_state&) = delete;
    sender_state(sender_state&&) = delete;
    sender_state& operator=(sender_state&&) = delete;
    ~sender_state() = default;

    explicit sender_state(const config& cfg) :
        datagram_slots(cfg.send_slots), messages(datagram_slots), payload_max_size(cfg.block_size),
        scratch(wire::header_size + cfg.block_size), header_store(datagram_slots * wire::header_size),
        payload_store(datagram_slots * payload_max_size), iovecs(datagram_slots), tags(datagram_slots),
        msg_confirms_capacity((payload_max_size / sizeof(uint64_t)) - wire::confirmation_prefix_words)
    {
        // As large as a batch gets: no round allocates.
        batch.reserve(datagram_slots);
        batch_tags.reserve(datagram_slots);
        for (size_t i = 0; i < datagram_slots; i++) {
            messages[i] = {};
            messages[i].msg_hdr.msg_iov = &iovecs[i].header_iovec;
            messages[i].msg_hdr.msg_iovlen = 2;
            iovecs[i].payload_iovec.iov_base = payload_area(i).data();
            iovecs[i].payload_iovec.iov_len = 0;
            iovecs[i].header_iovec.iov_base = header_of(i).data();
            iovecs[i].header_iovec.iov_len = wire::header_size;
        }
    }
};

void sender_thread_loop(context::impl& inst);

} // namespace mdp
