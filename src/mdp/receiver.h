#pragma once

// Receiver: packet reception and dispatch.

#include "mdp/buffer.h"
#include "mdp/context.h"
#include "stat_counters.h"
#include "wire.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <map>
#include <netinet/in.h>
#include <sys/socket.h>
#include <vector>

namespace mdp {

struct receiver_state
{
    // Datagrams a packet filter holds back, by release time: at most config::max_rx_held_datagrams.
    struct held_datagram
    {
        endpoint addr;
        buffer datagram;
    };
    std::multimap<std::chrono::steady_clock::time_point, held_datagram> held;

    // One contiguous slot per message of recvmmsg(): without receive coalescing a message is one datagram, the whole of it
    // with the header, and there are config::receive_slots slots, the most one call takes. With config::receive_coalescing
    // the kernel may hand over several datagrams of one sender as one message (UDP_GRO): a slot then holds the longest such
    // message and the control message that names the length of its datagrams, and there are coalesced_slots of them at most.
    static constexpr size_t coalesced_slot_size = 65535; // no UDP datagram, joined or not, is longer
    static constexpr size_t coalesced_slots = 64;        // 4 MiB of slots, and up to 64 messages of many datagrams a call
    struct control
    {
        alignas(cmsghdr) std::array<std::byte, CMSG_SPACE(sizeof(int))> raw{};
    };
    // config::receive_clock: with `call` the time that stamps what the datagrams of one call do is the one read when the
    // call returned (and, for held datagrams a filter releases, at their release).
    const bool clock_per_call;
    std::chrono::steady_clock::time_point call_time;
    [[nodiscard]] std::chrono::steady_clock::time_point now() const
    {
        return clock_per_call ? call_time : std::chrono::steady_clock::now();
    }

    // config::receive_gather_pause: the datagrams since the thread last looked, and when that was. With the key at 0 they
    // are not kept.
    static constexpr std::chrono::microseconds gather_interval{ 10 }; // faster than one datagram per this: pause
    static constexpr size_t gather_min_datagrams = 2;                 // fewer are no load to gather
    std::chrono::steady_clock::time_point gathered_at;

    const bool coalescing;
    const size_t datagram_size; // header + block_size: the same for data and confirmations; a longer datagram is cut to it
                                // and is malformed
    const size_t slot_size;
    const size_t slots;
    std::vector<struct mmsghdr> messages;
    std::vector<struct sockaddr_in> addrs;
    std::vector<struct iovec> iovecs;
    std::vector<control> controls;
    buffer storage;

    explicit receiver_state(const config& cfg) :
        clock_per_call(cfg.receive_clock == receive_clock_source::call), coalescing(cfg.receive_coalescing),
        datagram_size(datagram_header_size + cfg.block_size), slot_size(coalescing ? coalesced_slot_size : datagram_size),
        slots(coalescing ? std::min(cfg.receive_slots, coalesced_slots) : cfg.receive_slots), messages(slots), addrs(slots),
        iovecs(slots), controls(coalescing ? slots : 0), storage(slots * slot_size)
    {
        for (size_t i = 0; i < slots; i++) {
            messages[i] = {};
            iovecs[i].iov_base = slot(i).data();
            iovecs[i].iov_len = slot_size;
            messages[i].msg_hdr.msg_iov = &iovecs[i];
            messages[i].msg_hdr.msg_iovlen = 1;
            messages[i].msg_hdr.msg_name = &addrs[i];
            messages[i].msg_hdr.msg_namelen = sizeof(addrs[i]);
            if (coalescing) {
                messages[i].msg_hdr.msg_control = controls[i].raw.data();
                messages[i].msg_hdr.msg_controllen = controls[i].raw.size();
            }
        }
    }

    // The headers of `messages` point into the other members: neither copied nor moved.
    receiver_state(const receiver_state&) = delete;
    receiver_state& operator=(const receiver_state&) = delete;
    receiver_state(receiver_state&&) = delete;
    receiver_state& operator=(receiver_state&&) = delete;
    ~receiver_state() = default;

    std::span<std::byte> slot(size_t i) { return storage.span().subspan(i * slot_size, slot_size); }
};

// Validates, counts and dispatches one received datagram.
void handle_datagram(context::impl& inst, const endpoint& addr, std::span<const std::byte> datagram, bool truncated);

void receiver_thread_loop(context::impl& inst);

} // namespace mdp
