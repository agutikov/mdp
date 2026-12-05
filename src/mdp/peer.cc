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

// What a message to a silent peer takes to run out of retransmissions: the sum of the waits. The waits stop
// doubling after backoff_cap_exponent of them, so the sum is a product, whatever the retry limit; it saturates
// where a time point of now plus the sum still is one.
std::chrono::steady_clock::duration hold_limit_of(const mdp::config& c)
{
    constexpr auto most = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::duration::max() / 2);
    const int64_t waits = int64_t{ c.retransmission_retry_limit } + 1;
    const int64_t doubling = std::min<int64_t>(waits, mdp::backoff_cap_exponent);
    const int64_t units = (int64_t{ 1 } << doubling) - 1 + (waits - doubling) * (int64_t{ 1 } << mdp::backoff_cap_exponent);
    const auto base = c.packet_retransmission_timeout;
    return base > most / units ? most : base * units;
}

} // namespace

mdp_peer::mdp_peer(mdp::peer_id id,
                   const mdp::endpoint& addr,
                   const mdp::config& cfg,
                   std::shared_ptr<mdp::reassembly_budget> budget,
                   uint64_t incarnation,
                   mdp::recovery_set* instance_recovery) :
    id(id), addr(addr), created_ns(std::chrono::steady_clock::now().time_since_epoch().count()),
    latency(cfg.latency_histograms ? std::make_unique<mdp::latency_set>() : nullptr),
    recovery(cfg.recovery_histograms ? std::make_unique<mdp::recovery_set>() : nullptr), instance_recovery(instance_recovery),
    swin(sender_params(cfg)), rwin(receiver_params(cfg, std::move(budget))), hold_limit(hold_limit_of(cfg)), my_inc(incarnation)
{
    if (recovery && instance_recovery) {
        tap = std::make_unique<mdp::recovery_tap>(*recovery, *instance_recovery);
        swin.set_observer(tap.get());
    }
}

void mdp_peer::drop_run_state(std::vector<sender_window::event>& events)
{
    generation++;
    auto a = swin.abandon_all(std::chrono::steady_clock::now());
    apply(a.events);
    events.insert(events.end(), a.events.begin(), a.events.end());
    backlog.clear();
    rwin.reset();
    max_id_seen = 0;
    stale_seen = 0;
    stale_warn_at = 1;
    established = false;
    closing = false;
    hello_due.store(true, std::memory_order_relaxed);
}

mdp_peer::observation mdp_peer::observe(uint64_t author, uint64_t answers, std::vector<sender_window::event>& events)
{
    observation o;
    o.old_inc = peer_inc;
    if (peer_inc == 0) {
        peer_inc = author;
        hello_due.store(true, std::memory_order_relaxed);
    } else if (author > peer_inc) {
        drop_run_state(events);
        peer_inc = author;
        o.restarted = true;
    } else if (author < peer_inc) {
        o.stale = true;
        return o;
    }
    if (answers == my_inc) {
        established = true;
        o.answered = true;
    } else {
        // The peer does not know our incarnation yet.
        hello_due.store(true, std::memory_order_relaxed);
        o.foreign = answers != 0;
    }
    return o;
}

bool mdp_peer::refuse_path(std::vector<sender_window::event>& events)
{
    const bool first = !mtu_refused.exchange(true, std::memory_order_relaxed);
    std::lock_guard<std::mutex> lock(mtx);
    auto a = swin.abandon_all(std::chrono::steady_clock::now(), sender_window::event_kind::datagram_exceeds_mtu);
    apply(a.events);
    events.insert(events.end(), a.events.begin(), a.events.end());
    backlog.clear();
    while (!out_queue.empty()) {
        const queued_message m = std::move(out_queue.front());
        out_queue.pop_front();
        swin.skip(m.id);
        set_state(m.id, message_status::queued, message_status::datagram_exceeds_mtu);
        events.push_back({ sender_window::event_kind::datagram_exceeds_mtu, m.id, m.queued_at, {}, m.payload->size() });
    }
    return first;
}

void mdp_peer::reset_run(uint64_t candidate_incarnation, std::vector<sender_window::event>& events)
{
    std::lock_guard<std::mutex> lock(mtx);
    my_inc = mdp::wire::next_incarnation(candidate_incarnation, my_inc);
    drop_run_state(events);
}

mdp_peer::enqueue_result mdp_peer::enqueue(payload_ptr payload, size_t max_messages, size_t max_tracked, mdp::msg_id& id_out)
{
    std::lock_guard<std::mutex> lock(mtx);
    if (evicted) {
        return enqueue_result::evicted;
    }
    if (out_queue.size() + swin.pending() >= max_messages) {
        return enqueue_result::full;
    }
    if (last_id + 1 > mdp::wire::id_limit) {
        id_exhausted.store(true);
        return enqueue_result::exhausted;
    }
    id_out = ++last_id;
    out_queue.push_back({ id_out, std::move(payload), std::chrono::steady_clock::now() });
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
            case sender_window::event_kind::peer_restarted:
                set_state(e.id, message_status::sent, message_status::peer_restarted);
                break;
            case sender_window::event_kind::datagram_exceeds_mtu:
                set_state(e.id, message_status::sent, message_status::datagram_exceeds_mtu);
                break;
            case sender_window::event_kind::refused_by_peer:
                set_state(e.id, message_status::sent, message_status::refused_by_peer);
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
    // The peer is closing: what is queued for it is not sent, it ends refused (known not delivered).
    while (closing && !out_queue.empty()) {
        const queued_message m = std::move(out_queue.front());
        out_queue.pop_front();
        swin.skip(m.id);
        set_state(m.id, message_status::queued, message_status::refused_by_peer);
        events.push_back({ sender_window::event_kind::refused_by_peer, m.id, m.queued_at, {}, m.payload->size() });
    }
    if (!established) {
        // Data wait until the peer has answered our incarnation; a message that waits for as
        // long as the retransmissions of a sent one would take ends like it.
        while (!out_queue.empty() && out_queue.front().queued_at + hold_limit <= now) {
            const queued_message m = std::move(out_queue.front());
            out_queue.pop_front();
            swin.skip(m.id);
            set_state(m.id, message_status::queued, message_status::timed_out);
            events.push_back({ sender_window::event_kind::timeout, m.id, m.queued_at, {}, m.payload->size() });
        }
        return;
    }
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
        swin.on_sent(m.id, m.payload, now, m.queued_at);
        set_state(m.id, message_status::queued, message_status::sent);
        if (!swin.is_multipart(m.payload->size())) {
            items.push_back({ m.id, std::move(m.payload), false });
            room--;
        }
    }
}

sender_window::actions mdp_peer::on_closing_notice(const observation& o,
                                                   std::span<const uint64_t> ids,
                                                   mdp::time_point now,
                                                   bool& first)
{
    std::lock_guard<std::mutex> lock(mtx);
    first = !closing;
    closing = true;
    sender_window::actions a;
    if (o.answered) {
        a = swin.refuse(ids, now);
        apply(a.events);
    }
    return a;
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
    // Pinned and blacklisted are read again: both are set under mtx.
    if (pinned.load(std::memory_order_relaxed) || blacklisted.load(std::memory_order_relaxed) || !out_queue.empty() ||
        !backlog.empty() || !swin.empty() || !rwin.empty() || delivery_queue_length.load(std::memory_order_relaxed) != 0) {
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
    if (latency) {
        s.latency = latency->summary();
    }
    if (recovery) {
        s.recovery = recovery->summary();
    }
    {
        std::lock_guard<std::mutex> lock(mtx);
        s.gauges.pending_transmissions = swin.pending();
        s.gauges.pending_confirmations = rwin.confirmed() + rwin.delivered();
        s.gauges.incomplete_messages = rwin.incomplete();
        s.gauges.reassembly_bytes = rwin.reassembly_bytes();
        s.ccmid = swin.watermark();
        s.pccmid = rwin.pccmid();
    }
    s.path_mtu = path_mtu.load(std::memory_order_relaxed);
    s.mtu_refused = mtu_refused.load(std::memory_order_relaxed) ? 1 : 0;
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
    auto peer = std::make_shared<mdp_peer>(last_peer_id_++, addr, cfg_, budget_, incarnation_, recovery_);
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
