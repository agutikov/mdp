#pragma once

// Peers: per-peer state, pending confirmations, the peer table.

#include "mdp/config.h"
#include "mdp/messages.h"
#include "protocol.h"
#include "stat_counters.h"
#include "wire.h"

#include <atomic>
#include <chrono>
#include <cstdint>
#include <deque>
#include <map>
#include <memory>
#include <mutex>
#include <queue>
#include <vector>

struct mdp_transmission
{
    uint64_t id;

    mdp_msg_header header;

    std::vector<uint8_t> data;

    int retransmit_count = 0;
    std::chrono::steady_clock::time_point started;
    std::chrono::steady_clock::time_point next_restransmit;
};

struct mdp_confirmation
{
    uint64_t flags_and_id;

    int retransmit_count = 0;
    std::chrono::steady_clock::time_point next_restransmit;

    // `delay` is config::peer_heartbeat_delay.
    mdp_confirmation(uint64_t flags_and_id, std::chrono::milliseconds delay) :
        flags_and_id(flags_and_id), next_restransmit(std::chrono::steady_clock::now() + delay * 2)
    {
    }

    void inc(std::chrono::milliseconds delay)
    {
        retransmit_count++;
        next_restransmit += (1 << retransmit_count) * delay;
    }

    bool need_to_send() const { return next_restransmit < std::chrono::steady_clock::now(); }
};

struct mdp_peer
{
    uint64_t id;
    mdp::endpoint addr;

    // config::peer_heartbeat_delay, set when the peer is created.
    std::chrono::milliseconds heartbeat_delay{ 100 };

    // Pinned by connect(); blacklisted by blacklist(); time (steady clock,
    // nanoseconds since its epoch) of the last datagram from the peer, 0 = none.
    std::atomic<bool> pinned{ false };
    std::atomic<bool> blacklisted{ false };
    std::atomic<int64_t> last_rx_ns{ 0 };
    std::atomic<bool> rx_overflow_warned{ false };

    // Messages to send and the states of the sent ones, all under out_mutex.
    // Message ids to this peer are consecutive from 1, so `tracked[i]` is the
    // state of id `tracked_base + i`.
    struct queued_message
    {
        mdp::msg_id id;
        std::shared_ptr<const std::vector<std::byte>> payload;
    };
    std::mutex out_mutex;
    uint64_t last_sended_msg_id = 0;
    std::deque<queued_message> out_queue;
    std::deque<mdp::message_status> tracked;
    uint64_t tracked_base = 1;

    // Queues a message; false when `max_queue` messages already wait.
    bool enqueue(std::shared_ptr<const std::vector<std::byte>> payload,
                 size_t max_queue,
                 size_t max_tracked,
                 mdp::msg_id& id_out);
    // Moves up to `n` queued messages to `out`.
    void pop_queued(std::vector<queued_message>& out, size_t n);
    void mark_sent(mdp::msg_id id);
    // True when `id` was a sent message that was not yet known as received.
    bool mark_received(mdp::msg_id id);
    mdp::message_status state_of(mdp::msg_id id);
    std::vector<mdp::message_info> states();

    // Written by the receiver thread, read by the sender thread and by
    // statistics snapshots: relaxed atomics (plain loads and stores, no ordering).
    std::atomic<uint64_t> complete_confirmed_msg_id{ 0 };
    std::atomic<uint64_t> peers_complete_confirmed_msg_id{ 0 };

    // Counters of the datagrams attributed to this peer.
    atomic_counters ctrs;

    // Gauges that are not read under a lock are mirrored by the thread that
    // changes the underlying state.
    std::atomic<uint64_t> pending_transmissions{ 0 };
    std::atomic<uint64_t> pending_confirmations{ 0 }; // size of `confirmations`
    std::atomic<uint64_t> incomplete_messages{ 0 };
    std::atomic<uint64_t> delivery_queue_length{ 0 };

    std::chrono::steady_clock::time_point last_heartbeat_sent = std::chrono::steady_clock::now();

    int client_socket_fd = -1;

    // map of started transmissions with confirmation waiters
    std::map<uint64_t, mdp_transmission> transmissions;

    // map of receiving multipart messages
    // not implemented

    // Confirmations that were not sent yet
    std::queue<std::vector<uint64_t>> first_confirmations;
    std::mutex first_confirmations_mutex;
    uint64_t first_confirmations_entries = 0; // under first_confirmations_mutex

    void push_confirmation(uint64_t flags_and_id)
    {
        std::lock_guard<std::mutex> lock(first_confirmations_mutex);

        if (first_confirmations.back().size() >= CONFIRMATION_BATCH_SIZE) {
            first_confirmations.push(std::vector<uint64_t>());
        }
        first_confirmations.back().push_back(flags_and_id | MDP_MSG_FLAGS(MDP_MSG_FLAG_DELIVERED));
        first_confirmations_entries++;
    }
    uint64_t first_confirmations_size()
    {
        std::lock_guard<std::mutex> lock(first_confirmations_mutex);
        return first_confirmations_entries;
    }
    std::vector<uint64_t> get_first_confirmations_portion()
    {
        std::lock_guard<std::mutex> lock(first_confirmations_mutex);

        if (first_confirmations.front().size() > 0) {
            if (first_confirmations.size() == 1) {
                first_confirmations.push(std::vector<uint64_t>());
            }

            std::vector<uint64_t> first(std::move(first_confirmations.front()));

            first_confirmations.pop();
            first_confirmations_entries -= first.size();

            return first;
        }

        return {};
    }

    // map of confirmations, waiting for trimming by peer's complete_confirmed_msg_id
    // all modifications are done in sender thread
    std::map<uint64_t, mdp_confirmation> confirmations;

    // Returns false when the number of pending confirmations exceeds the limit
    // (1,000,000); the caller reports the error to the instance owner.
    bool add_pending_confirmations(const std::vector<uint64_t>& cnfrmns)
    {
        for (auto flags_and_id : cnfrmns) {
            confirmations.emplace(MDP_GET_ID(flags_and_id), mdp_confirmation(flags_and_id, heartbeat_delay));
        }

        pending_confirmations.store(confirmations.size(), std::memory_order_relaxed);
        return confirmations.size() <= 1000000;
    }

    void trim_confirmations()
    {
        uint64_t pccmid = peers_complete_confirmed_msg_id.load(std::memory_order_relaxed);
        while (!confirmations.empty() && confirmations.begin()->first <= pccmid) {
            confirmations.erase(confirmations.begin()->first);
        }
        pending_confirmations.store(confirmations.size(), std::memory_order_relaxed);
    }

    std::vector<uint64_t> get_confirmations_to_send()
    {
        std::vector<uint64_t> result;

        // Filter and limit
        for (auto& p : confirmations) {
            mdp_confirmation& c = p.second;
            if (c.need_to_send()) {
                result.push_back(c.flags_and_id);
                c.inc(heartbeat_delay);
            }
            if (result.size() >= CONFIRMATION_BATCH_SIZE) {
                break;
            }
        }

        return result;
    }

    mdp_peer() { first_confirmations.push(std::vector<uint64_t>()); }

    mdp::peer_stats stats_snapshot();
};

// The peers of one instance, keyed by remote endpoint.
class peer_table
{
public:
    explicit peer_table(std::chrono::milliseconds heartbeat_delay) : heartbeat_delay(heartbeat_delay) {}

    std::vector<std::shared_ptr<mdp_peer>> get_all_peers();

    std::shared_ptr<mdp_peer> get_peer_by_id(mdp::peer_id id);

    std::shared_ptr<mdp_peer> get_peer_by_addr(const mdp::endpoint& addr);

    std::shared_ptr<mdp_peer> new_peer(const mdp::endpoint& addr);

    // `created` (optional) tells whether the peer is new.
    std::shared_ptr<mdp_peer> get_or_create_peer(const mdp::endpoint& addr, bool* created = nullptr);

    size_t size();

private:
    std::chrono::milliseconds heartbeat_delay;
    std::atomic<uint64_t> last_peer_id{ 0 };
    std::map<mdp::endpoint, std::shared_ptr<mdp_peer>> peer_by_addr;
    std::map<mdp::peer_id, std::shared_ptr<mdp_peer>> peer_by_id;
    std::mutex peer_mutex;
};
