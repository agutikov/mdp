#include "peer.h"

#include <algorithm>
#include <iterator>

using mdp::message_status;
using mdp::sender_window;

namespace {

sender_window::params sender_params(const mdp::config& c)
{
    sender_window::params p;
    p.retransmission_timeout = c.packet_retransmission_timeout;
    p.max_retries = c.retransmission_retry_limit;
    p.delivery_timeout = c.delivery_timeout;
    p.block_size = c.block_size;
    return p;
}

mdp::receiver_window::params receiver_params(const mdp::config& c, std::shared_ptr<mdp::reassembly_budget> budget)
{
    mdp::receiver_window::params p;
    p.delay = c.peer_heartbeat_delay;
    p.max_retries = c.delivered_repeats;
    p.max_message_size = c.max_message_size;
    p.block_size = c.block_size;
    p.reassembly_timeout = c.reassembly_timeout;
    p.budget = std::move(budget);
    return p;
}

} // namespace

mdp_peer::mdp_peer(mdp::peer_id id,
                   const mdp::endpoint& addr,
                   const mdp::config& cfg,
                   std::shared_ptr<mdp::reassembly_budget> budget) :
    id(id), addr(addr), created_ns(std::chrono::steady_clock::now().time_since_epoch().count()), swin(sender_params(cfg)),
    rwin(receiver_params(cfg, std::move(budget)))
{
}

mdp_peer::enqueue_result mdp_peer::enqueue(payload_ptr payload, size_t max_messages, size_t max_tracked, mdp::msg_id& id_out)
{
    std::lock_guard<std::mutex> lock(mtx);
    if (out_queue.size() + swin.pending() >= max_messages) {
        return enqueue_result::full;
    }
    if (last_id + 1 > mdp::wire::id_limit) {
        id_exhausted.store(true);
        return enqueue_result::exhausted;
    }
    id_out = ++last_id;
    out_queue.push_back({ id_out, std::move(payload) });
    tracked.push_back(message_status::queued);
    while (tracked.size() > max_tracked) {
        tracked.pop_front();
        tracked_base++;
    }
    return enqueue_result::ok;
}

void mdp_peer::set_state(mdp::msg_id id, message_status from, message_status to)
{
    if (id >= tracked_base && id - tracked_base < tracked.size()) {
        auto& st = tracked[id - tracked_base];
        if (st == from) {
            st = to;
        }
    }
}

void mdp_peer::apply(const std::vector<sender_window::event>& events)
{
    for (const auto& e : events) {
        switch (e.kind) {
            case sender_window::event_kind::received:
                set_state(e.id, message_status::sent, message_status::received_by_peer);
                break;
            case sender_window::event_kind::delivered:
                set_state(e.id, message_status::received_by_peer, message_status::delivered_by_peer);
                break;
            case sender_window::event_kind::timeout:
                set_state(e.id, message_status::sent, message_status::timed_out);
                break;
            case sender_window::event_kind::delivery_timeout:
                break;
        }
    }
}

void mdp_peer::collect_tx(mdp::time_point now,
                          size_t room,
                          size_t max_span,
                          std::vector<tx_item>& items,
                          std::vector<sender_window::event>& events)
{
    std::lock_guard<std::mutex> lock(mtx);
    auto a = swin.poll(now);
    for (auto& t : a.retransmit) {
        backlog.push_back(std::move(t));
    }
    apply(a.events);
    events.insert(events.end(), a.events.begin(), a.events.end());

    while (room > 0 && !backlog.empty()) {
        auto& t = backlog.front();
        items.push_back({ t.id, std::move(t.payload), true });
        backlog.pop_front();
        room--;
    }
    // Blocks of messages already started (retransmissions first), then the
    // queued messages in order: a message is started only when the blocks of the
    // earlier ones are all out or the room is used up.
    for (;;) {
        auto t = swin.take(now, room);
        apply(t.events);
        events.insert(events.end(), t.events.begin(), t.events.end());
        for (auto& x : t.retransmit) {
            items.push_back({ x.id, std::move(x.payload), x.attempt > 0, true, x.block });
            room--;
        }
        if (room == 0 || out_queue.empty() || swin.last_sent() - swin.watermark() >= max_span) {
            break;
        }
        queued_message m = std::move(out_queue.front());
        out_queue.pop_front();
        swin.on_sent(m.id, m.payload, now);
        set_state(m.id, message_status::queued, message_status::sent);
        if (!swin.is_multipart(m.payload->size())) {
            items.push_back({ m.id, std::move(m.payload), false });
            room--;
        }
    }
}

sender_window::actions mdp_peer::on_entries(std::span<const uint64_t> entries, mdp::time_point now)
{
    std::lock_guard<std::mutex> lock(mtx);
    auto a = swin.on_entries(entries, now);
    apply(a.events);
    return a;
}

uint64_t mdp_peer::block_count(mdp::msg_id id)
{
    std::lock_guard<std::mutex> lock(mtx);
    return swin.block_count(id);
}

sender_window::actions mdp_peer::on_block_entry(const mdp::wire::entry_view& e, mdp::time_point now)
{
    std::lock_guard<std::mutex> lock(mtx);
    auto a = swin.on_block_entry(e.id, e.bits, now);
    apply(a.events);
    return a;
}

uint64_t mdp_peer::announce_watermark()
{
    std::lock_guard<std::mutex> lock(mtx);
    return swin.watermark();
}

uint64_t mdp_peer::take_anomalies()
{
    std::lock_guard<std::mutex> lock(mtx);
    uint64_t n = swin.anomalies() - anomalies_reported;
    anomalies_reported = swin.anomalies();
    return n;
}

message_status mdp_peer::state_of(mdp::msg_id id)
{
    std::lock_guard<std::mutex> lock(mtx);
    if (id >= tracked_base && id - tracked_base < tracked.size()) {
        return tracked[id - tracked_base];
    }
    return message_status::unknown;
}

std::vector<mdp::message_info> mdp_peer::states()
{
    std::lock_guard<std::mutex> lock(mtx);
    std::vector<mdp::message_info> r;
    r.reserve(tracked.size());
    for (size_t i = 0; i < tracked.size(); i++) {
        r.push_back({ tracked_base + i, tracked[i] });
    }
    return r;
}

bool mdp_peer::evict_if_idle(std::chrono::steady_clock::time_point now, std::chrono::milliseconds silence)
{
    if (pinned.load(std::memory_order_relaxed) || blacklisted.load(std::memory_order_relaxed)) {
        return false;
    }
    int64_t last = std::max(last_rx_ns.load(std::memory_order_relaxed), created_ns);
    if (now.time_since_epoch().count() - last < std::chrono::duration_cast<std::chrono::nanoseconds>(silence).count()) {
        return false;
    }
    std::lock_guard<std::mutex> lock(mtx);
    if (!out_queue.empty() || !backlog.empty() || !swin.empty() || !rwin.empty() ||
        delivery_queue_length.load(std::memory_order_relaxed) != 0) {
        return false;
    }
    evicted = true;
    return true;
}

mdp::peer_stats mdp_peer::stats_snapshot()
{
    mdp::peer_stats s;
    s.id = id;
    s.address = mdp::to_string(addr);
    s.counters = ctrs.load();
    {
        std::lock_guard<std::mutex> lock(mtx);
        s.gauges.pending_transmissions = swin.pending();
        s.gauges.pending_confirmations = rwin.confirmed() + rwin.delivered();
        s.gauges.incomplete_messages = rwin.incomplete();
        s.gauges.reassembly_bytes = rwin.reassembly_bytes();
        s.ccmid = swin.watermark();
        s.pccmid = rwin.pccmid();
    }
    s.gauges.delivery_queue_length = delivery_queue_length.load(std::memory_order_relaxed);
    return s;
}

std::vector<std::shared_ptr<mdp_peer>> peer_table::get_all_peers()
{
    std::vector<std::shared_ptr<mdp_peer>> all_peers;

    std::lock_guard<std::mutex> lock(peer_mutex_);
    std::transform(peer_by_id_.begin(), peer_by_id_.end(), std::back_inserter(all_peers), [](auto& p) { return p.second; });

    return all_peers;
}

std::shared_ptr<mdp_peer> peer_table::get_peer_by_id(mdp::peer_id id)
{
    std::lock_guard<std::mutex> lock(peer_mutex_);
    auto it = peer_by_id_.find(id);
    return it == peer_by_id_.end() ? nullptr : it->second;
}

std::shared_ptr<mdp_peer> peer_table::get_peer_by_addr(const mdp::endpoint& addr)
{
    std::lock_guard<std::mutex> lock(peer_mutex_);
    auto it = peer_by_addr_.find(addr);
    return it == peer_by_addr_.end() ? nullptr : it->second;
}

std::shared_ptr<mdp_peer> peer_table::get_or_create_peer(const mdp::endpoint& addr, bool* created)
{
    std::lock_guard<std::mutex> lock(peer_mutex_);
    auto it = peer_by_addr_.find(addr);
    if (it != peer_by_addr_.end()) {
        if (created) {
            *created = false;
        }
        return it->second;
    }
    auto peer = std::make_shared<mdp_peer>(last_peer_id_++, addr, cfg_, budget_);
    peer_by_addr_.emplace(addr, peer);
    peer_by_id_.emplace(peer->id, peer);
    if (created) {
        *created = true;
    }
    return peer;
}

void peer_table::erase(const std::shared_ptr<mdp_peer>& peer)
{
    std::lock_guard<std::mutex> lock(peer_mutex_);
    peer_by_addr_.erase(peer->addr);
    peer_by_id_.erase(peer->id);
}

size_t peer_table::size()
{
    std::lock_guard<std::mutex> lock(peer_mutex_);
    return peer_by_addr_.size();
}
