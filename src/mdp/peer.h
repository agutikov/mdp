#pragma once

// Peers: per-peer state, pending confirmations, the peer table.

#include "mdp/config.h"
#include "protocol.h"
#include "wire.h"

#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <list>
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

    mdp_confirmation(uint64_t flags_and_id) :
        flags_and_id(flags_and_id), next_restransmit(std::chrono::steady_clock::now() + heartbeat_period * 2)
    {
    }

    void inc()
    {
        retransmit_count++;
        next_restransmit += (1 << retransmit_count) * heartbeat_period;
    }

    bool need_to_send() const { return next_restransmit < std::chrono::steady_clock::now(); }
};

struct mdp_peer
{
    uint64_t id;
    mdp::endpoint addr;

    uint64_t last_sended_msg_id = 0;
    uint64_t complete_confirmed_msg_id = 0;
    uint64_t peers_complete_confirmed_msg_id = 0;

    std::chrono::steady_clock::time_point last_heartbeat_sent = std::chrono::steady_clock::now();

    int client_socket_fd = -1;

    // map of started transmissions with confirmation waiters
    std::map<uint64_t, mdp_transmission> transmissions;

    // map of receiving multipart messages
    // not implemented

    // Confirmations that were not sent yet
    std::queue<std::vector<uint64_t>> first_confirmations;
    std::mutex first_confirmations_mutex;

    void push_confirmation(uint64_t flags_and_id)
    {
        std::lock_guard<std::mutex> lock(first_confirmations_mutex);

        if (first_confirmations.back().size() >= CONFIRMATION_BATCH_SIZE) {
            first_confirmations.push(std::vector<uint64_t>());
        }
        first_confirmations.back().push_back(flags_and_id | MDP_MSG_FLAGS(MDP_MSG_FLAG_DELIVERED));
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
            confirmations.emplace(MDP_GET_ID(flags_and_id), flags_and_id);
        }

        if (confirmations.size() > 1000000) {
            printf("ERROR: Confirmations not trimming\n");
            return false;
        }
        return true;
    }

    void trim_confirmations()
    {
        while (!confirmations.empty() && confirmations.begin()->first <= peers_complete_confirmed_msg_id) {
            confirmations.erase(confirmations.begin()->first);
        }
    }

    std::vector<uint64_t> get_confirmations_to_send()
    {
        std::vector<uint64_t> result;

        // Filter and limit
        for (auto& p : confirmations) {
            mdp_confirmation& c = p.second;
            if (c.need_to_send()) {
                result.push_back(c.flags_and_id);
                c.inc();
            }
            if (result.size() >= CONFIRMATION_BATCH_SIZE) {
                break;
            }
        }

        return result;
    }

    // list of received messages, sinle-packet messages goes directly here
    std::list<std::vector<uint8_t>> rcvd;

    mdp_peer() { first_confirmations.push(std::vector<uint64_t>()); }

    void print()
    {
        printf("peer %lu %s: ccmid=%lu pccmid=%lu\n",
               id,
               mdp::to_string(addr).c_str(),
               complete_confirmed_msg_id,
               peers_complete_confirmed_msg_id);
    }
};

// The peers of one instance, keyed by remote endpoint.
class peer_table
{
public:
    std::vector<std::shared_ptr<mdp_peer>> get_all_peers();

    void dump_peers();

    std::shared_ptr<mdp_peer> get_peer_by_addr(const mdp::endpoint& addr);

    std::shared_ptr<mdp_peer> new_peer(const mdp::endpoint& addr);

    std::shared_ptr<mdp_peer> get_or_create_peer(const mdp::endpoint& addr);

    size_t size();

private:
    std::atomic<uint64_t> last_peer_id{ 0 };
    std::map<mdp::endpoint, std::shared_ptr<mdp_peer>> peer_by_addr;
    std::mutex peer_mutex;
};
