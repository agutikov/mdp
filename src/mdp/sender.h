#pragma once

// The engine's sends: datagram preparation and sendmmsg().

#include "mdp/buffer.h"
#include "mdp/context.h"
#include "memory_plan.h"
#include "peer.h"
#include "stat_counters.h"
#include "wake.h"
#include "wire.h"

#include <algorithm>
#include <array>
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
    bool early = false;          // sent again before its timer
    bool block = false;          // a block of a message larger than one datagram
    bool segmentable = true;     // may share one message to the kernel with its neighbours (UDP_SEGMENT)
};

// Whether the engine holds its next data back (config::send_wait), asked when a round of sends found nothing: `sent`
// datagrams went since the last time it was asked, `cycle` ago, and the engine last had nothing to do for `waited`. With
// each policy that pauses, messages that arrive meanwhile go in one call instead of one call for each few datagrams: an
// engine that sends each message as it appears spends more on its calls than the batching it lost would have.
inline bool sender_gathers(const config& cfg, size_t sent, std::chrono::nanoseconds cycle, std::chrono::nanoseconds waited)
{
    switch (cfg.send_wait) {
        case send_wait_policy::gather_by_rate:
            return sent >= cfg.send_wait_min_datagrams &&
                   cycle < cfg.send_wait_interval * static_cast<std::chrono::microseconds::rep>(sent);
        case send_wait_policy::gather_after_short_wait:
            return waited < cfg.send_wait_interval;
        case send_wait_policy::gather_after_round:
            return sent >= cfg.send_wait_min_datagrams;
        case send_wait_policy::no_gather:
        case send_wait_policy::fixed_sleep:
            break;
    }
    return false;
}

struct sender_state
{
    static constexpr std::chrono::milliseconds max_idle_wait{ 1 };     // the longest the engine waits between two rounds
    static constexpr std::chrono::milliseconds eviction_period{ 100 }; // between two looks for idle peers

    const size_t datagram_slots; // datagrams prepared in one round, at most (config::send_slots)
    size_t msg_count = 0;        // datagrams prepared in this round
    std::vector<struct mmsghdr> messages;

    // Payload of a full datagram (block_size).
    size_t payload_max_size;

    // Scratch space for one whole datagram (the packet filter reads datagrams).
    buffer scratch;

    // Per datagram slot: room for its serialized header and for its payload. A message of one datagram uses neither:
    // its iovecs point into its message slot (payload_memory.h), where the header is written in front of the payload.
    buffer header_store;
    buffer payload_store;
    std::vector<mdp_iovecs> iovecs;

    // With config::send_from_payload the payload iovec of a block points into the message's buffer, and the slot
    // holds that buffer until the datagrams of the round have been given to the kernel: a confirmation that arrives
    // between preparing and sending ends the message and would free it. Empty without the key.
    std::vector<std::shared_ptr<const buffer>> pinned;

    // What each prepared datagram is, for the counters when it is sent.
    std::vector<tx_tag> tags;

    // What a round collects, peer by peer, kept for its memory.
    std::vector<mdp_peer::tx_item> items;
    std::vector<sender_window::event> events;
    std::vector<receiver_window::entry_out> entries;
    std::vector<uint64_t> words;
    std::vector<msg_id> refused_ids;
    // The peers whose message slots datagrams of this round may point into (message_slots::hold).
    std::vector<mdp_peer*> holding;

    // The datagrams of this round that are sent (the prepared ones minus those a
    // packet filter dropped or held back, plus delayed ones that are due).
    std::vector<struct mmsghdr> batch;
    std::vector<tx_tag> batch_tags;

    // Segmentation offload (UDP_SEGMENT): consecutive datagrams of the batch for one peer that have the same size (the last one
    // may be shorter) go to the kernel as one message that it cuts into datagrams again, so that the datagrams on the wire are
    // the same and the kernel's work per datagram is smaller. `gso_messages` are those messages, `gso_datagrams` the datagrams
    // of each. A datagram of a message longer than config::send_segmentation_max_message stays a message of its own
    // (tx_tag::segmentable). A kernel or device that does not take segmentation turns it off for good (`segmentation`).
    static constexpr size_t gso_max_segments = 64; // UDP_MAX_SEGMENTS of the kernel
    static constexpr size_t gso_max_bytes = 65507; // the largest UDP payload
    bool segmentation;
    struct gso_control
    {
        alignas(cmsghdr) std::array<std::byte, CMSG_SPACE(sizeof(uint16_t))> raw{};
    };
    std::vector<struct mmsghdr> gso_messages;
    std::vector<size_t> gso_datagrams;
    std::vector<iovec> gso_iovecs;
    std::vector<gso_control> gso_controls;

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

    // The records of the peer table, kept until the table changes.
    std::vector<std::shared_ptr<mdp_peer>> peers;
    uint64_t peers_generation = 0;

    // Gathering (config::send_wait): when the question was last asked, the datagrams since, how long the engine last had
    // nothing to do, and the time until which data are held back.
    std::chrono::steady_clock::time_point wait_entered;
    size_t sent_since_wait = 0;
    std::chrono::nanoseconds last_wait{ 0 };
    std::chrono::steady_clock::time_point data_after;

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

    sender_state(const config& cfg, const memory_plan& plan) :
        datagram_slots(cfg.send_slots), messages(datagram_slots), payload_max_size(cfg.block_size),
        scratch(wire::header_size + cfg.block_size), header_store(datagram_slots * wire::header_size),
        payload_store(datagram_slots * payload_max_size), iovecs(datagram_slots),
        pinned(cfg.send_from_payload ? datagram_slots : 0), tags(datagram_slots), segmentation(cfg.send_segmentation),
        msg_confirms_capacity((payload_max_size / sizeof(uint64_t)) - wire::confirmation_prefix_words)
    {
        // As large as a round gets: no round allocates. The stores are written now, as the rest of the memory is.
        std::ranges::fill(scratch.span(), std::byte{});
        std::ranges::fill(header_store.span(), std::byte{});
        std::ranges::fill(payload_store.span(), std::byte{});
        items.reserve(datagram_slots);
        events.reserve(plan.span);
        entries.reserve(std::min<size_t>(plan.span, cfg.max_confirmation_datagrams_per_peer * msg_confirms_capacity));
        words.reserve(msg_confirms_capacity);
        refused_ids.reserve(payload_max_size / sizeof(uint64_t));
        holding.reserve(plan.peers);
        peers.reserve(plan.peers);
        batch.reserve(datagram_slots);
        batch_tags.reserve(datagram_slots);
        if (segmentation) {
            gso_messages.reserve(datagram_slots);
            gso_datagrams.reserve(datagram_slots);
            gso_iovecs.reserve(2 * datagram_slots);
            gso_controls.resize(datagram_slots);
        }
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

// One round of sends, with the engine lock held: idle peers are evicted, confirmations, heartbeats and data are
// prepared and given to the kernel. Whether anything was.
bool send_round(context::impl& inst, std::chrono::steady_clock::time_point now);

} // namespace mdp
