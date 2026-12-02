#include "peer.h"

#include <algorithm>
#include <atomic>
#include <iterator>

std::vector<std::shared_ptr<mdp_peer>> peer_table::get_all_peers()
{
    std::vector<std::shared_ptr<mdp_peer>> all_peers;

    std::lock_guard<std::mutex> lock(peer_mutex);
    std::transform(peer_by_addr.begin(), peer_by_addr.end(), std::back_inserter(all_peers), [](auto p) { return p.second; });

    return all_peers;
}

mdp::peer_stats mdp_peer::stats_snapshot()
{
    mdp::peer_stats s;
    s.id = id;
    s.address = mdp::to_string(addr);
    s.counters = ctrs.load();
    s.gauges.pending_transmissions = pending_transmissions.load(std::memory_order_relaxed);
    s.gauges.pending_confirmations = pending_confirmations.load(std::memory_order_relaxed) + first_confirmations_size();
    s.gauges.incomplete_messages = incomplete_messages.load(std::memory_order_relaxed);
    s.gauges.delivery_queue_length = delivery_queue_length.load(std::memory_order_relaxed);
    s.ccmid = complete_confirmed_msg_id.load(std::memory_order_relaxed);
    s.pccmid = peers_complete_confirmed_msg_id.load(std::memory_order_relaxed);
    return s;
}

std::shared_ptr<mdp_peer> peer_table::get_peer_by_addr(const mdp::endpoint& addr)
{
    std::lock_guard<std::mutex> lock(peer_mutex);

    auto peer_it = peer_by_addr.find(addr);
    if (peer_it == peer_by_addr.end()) {
        return nullptr;
    } else {
        return peer_it->second;
    }
}

std::shared_ptr<mdp_peer> peer_table::new_peer(const mdp::endpoint& addr)
{
    auto peer = std::make_shared<mdp_peer>();
    peer->id = last_peer_id.fetch_add(1);
    peer->addr = addr;

    {
        std::lock_guard<std::mutex> lock(peer_mutex);

        peer_by_addr.emplace(std::make_pair(peer->addr, peer));
    }

    return peer;
}

std::shared_ptr<mdp_peer> peer_table::get_or_create_peer(const mdp::endpoint& addr, bool* created)
{
    auto peer = get_peer_by_addr(addr);
    if (created) {
        *created = !peer;
    }
    if (!peer) {
        peer = new_peer(addr);
    }
    return peer;
}

size_t peer_table::size()
{
    std::lock_guard<std::mutex> lock(peer_mutex);
    return peer_by_addr.size();
}
