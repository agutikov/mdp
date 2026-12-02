#include "peer.h"

#include <algorithm>
#include <atomic>
#include <iterator>

std::atomic<uint64_t> last_peer_id = 0;

std::map<mdp_endpoint_t, std::shared_ptr<mdp_peer>> peer_by_addr;
std::mutex peer_mutex;

std::vector<std::shared_ptr<mdp_peer>> get_all_peers()
{
    std::vector<std::shared_ptr<mdp_peer>> all_peers;

    std::lock_guard<std::mutex> lock(peer_mutex);
    std::transform(peer_by_addr.begin(), peer_by_addr.end(), std::back_inserter(all_peers), [](auto p) { return p.second; });

    return all_peers;
}

void dump_peers()
{
    auto all_peers = get_all_peers();

    for (auto peer : all_peers) {
        peer->print();
    }
}

std::shared_ptr<mdp_peer> get_peer_by_addr(const mdp_endpoint_t& addr)
{
    std::lock_guard<std::mutex> lock(peer_mutex);

    auto peer_it = peer_by_addr.find(addr);
    if (peer_it == peer_by_addr.end()) {
        return nullptr;
    } else {
        return peer_it->second;
    }
}

std::shared_ptr<mdp_peer> new_peer(const mdp_endpoint_t& addr)
{
    printf("new peer %s\n", to_string(addr).c_str());
    auto peer = std::make_shared<mdp_peer>();
    peer->id = last_peer_id.fetch_add(1);
    peer->addr = addr;

    {
        std::lock_guard<std::mutex> lock(peer_mutex);

        peer_by_addr.emplace(std::make_pair(peer->addr, peer));
    }

    return peer;
}

std::shared_ptr<mdp_peer> get_or_create_peer(const mdp_endpoint_t& addr)
{
    auto peer = get_peer_by_addr(addr);
    // printf("get_or_create_peer %s %s %p %lu\n", std::string(addr).c_str(), peer ? std::string(peer->addr).c_str() : "null",
    // peer.get(), peer_by_addr.size());
    if (!peer) {
        peer = new_peer(addr);
    }
    return peer;
}
