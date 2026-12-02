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

void peer_table::dump_peers()
{
    auto all_peers = get_all_peers();

    for (auto peer : all_peers) {
        peer->print();
    }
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
    printf("new peer %s\n", mdp::to_string(addr).c_str());
    auto peer = std::make_shared<mdp_peer>();
    peer->id = last_peer_id.fetch_add(1);
    peer->addr = addr;

    {
        std::lock_guard<std::mutex> lock(peer_mutex);

        peer_by_addr.emplace(std::make_pair(peer->addr, peer));
    }

    return peer;
}

std::shared_ptr<mdp_peer> peer_table::get_or_create_peer(const mdp::endpoint& addr)
{
    auto peer = get_peer_by_addr(addr);
    // printf("get_or_create_peer %s %s %p %lu\n", std::string(addr).c_str(), peer ? std::string(peer->addr).c_str() : "null",
    // peer.get(), peer_by_addr.size());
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
