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

std::shared_ptr<mdp_peer> peer_table::get_peer_by_id(mdp::peer_id id)
{
    std::lock_guard<std::mutex> lock(peer_mutex);
    auto it = peer_by_id.find(id);
    return it == peer_by_id.end() ? nullptr : it->second;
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
    peer->heartbeat_delay = heartbeat_delay;

    {
        std::lock_guard<std::mutex> lock(peer_mutex);

        peer_by_addr.emplace(std::make_pair(peer->addr, peer));
        peer_by_id.emplace(peer->id, peer);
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

bool mdp_peer::enqueue(std::shared_ptr<const std::vector<std::byte>> payload,
                       size_t max_queue,
                       size_t max_tracked,
                       mdp::msg_id& id_out)
{
    std::lock_guard<std::mutex> lock(out_mutex);
    if (out_queue.size() >= max_queue) {
        return false;
    }
    id_out = ++last_sended_msg_id;
    out_queue.push_back({ id_out, std::move(payload) });
    tracked.push_back(mdp::message_status::queued);
    while (tracked.size() > max_tracked) {
        tracked.pop_front();
        tracked_base++;
    }
    return true;
}

void mdp_peer::pop_queued(std::vector<queued_message>& out, size_t n)
{
    std::lock_guard<std::mutex> lock(out_mutex);
    while (n > 0 && !out_queue.empty()) {
        out.push_back(std::move(out_queue.front()));
        out_queue.pop_front();
        n--;
    }
}

void mdp_peer::mark_sent(mdp::msg_id id)
{
    std::lock_guard<std::mutex> lock(out_mutex);
    if (id >= tracked_base && id - tracked_base < tracked.size()) {
        auto& st = tracked[id - tracked_base];
        if (st == mdp::message_status::queued) {
            st = mdp::message_status::sent;
        }
    }
}

bool mdp_peer::mark_received(mdp::msg_id id)
{
    std::lock_guard<std::mutex> lock(out_mutex);
    if (id >= tracked_base && id - tracked_base < tracked.size()) {
        auto& st = tracked[id - tracked_base];
        if (st == mdp::message_status::sent) {
            st = mdp::message_status::received_by_peer;
            return true;
        }
    }
    return false;
}

mdp::message_status mdp_peer::state_of(mdp::msg_id id)
{
    std::lock_guard<std::mutex> lock(out_mutex);
    if (id >= tracked_base && id - tracked_base < tracked.size()) {
        return tracked[id - tracked_base];
    }
    return mdp::message_status::unknown;
}

std::vector<mdp::message_info> mdp_peer::states()
{
    std::lock_guard<std::mutex> lock(out_mutex);
    std::vector<mdp::message_info> r;
    r.reserve(tracked.size());
    for (size_t i = 0; i < tracked.size(); i++) {
        r.push_back({ tracked_base + i, tracked[i] });
    }
    return r;
}
