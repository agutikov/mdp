#include "peer.h"

#include "mdp/config.h"
#include "mdp/messages.h"
#include "mdp/stats.h"
#include "receiver_window.h"
#include "sender_window.h"
#include "timing.h"
#include "wire.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <iterator>
#include <memory>
#include <mutex>
#include <span>
#include <utility>
#include <vector>

namespace mdp {

namespace {

constexpr size_t percent = 100;

sender_window::params sender_params(const config& c)
{
    sender_window::params p;
    p.retransmission_timeout = c.packet_retransmission_timeout;
    p.max_retries = c.retransmission_retry_limit;
    p.max_backoff_doublings = c.max_backoff_doublings;
    p.block_size = c.block_size;
    p.id_span = c.max_enqueued_packets;
    p.early_distance = c.early_retransmission_distance;
    return p;
}

// The new blocks of a message after which its progress is reported at once: config::blocks_per_progress_report, and
// never more than half of this instance's own limit in flight. The limit that matters is the sender's, which no packet
// says; with the two ends configured alike, a limit smaller than the count would leave a large message one limit per
// report period.
size_t report_count(const config& c)
{
    if (c.max_datagrams_in_flight == 0) {
        return c.blocks_per_progress_report;
    }
    return std::min(c.blocks_per_progress_report, std::max<size_t>(1, c.max_datagrams_in_flight / 2));
}

receiver_window::params receiver_params(const config& c, std::shared_ptr<reassembly_budget> budget)
{
    receiver_window::params p;
    p.delay = c.peer_heartbeat_delay;
    p.repeat_delay = c.confirmation_repeat_base();
    p.max_backoff_doublings = c.max_backoff_doublings;
    p.id_span = c.max_enqueued_packets;
    p.max_message_size = c.max_message_size;
    p.block_size = c.block_size;
    p.reassembly_timeout = c.reassembly_timeout;
    p.report_blocks = report_count(c);
    p.budget = std::move(budget);
    return p;
}

// What a message to a silent peer takes to run out of retransmissions: the sum of the waits. The waits stop
// doubling after max_backoff_doublings of them, so the sum is a product, whatever the retry limit; it saturates
// where a time point of now plus the sum still is one.
std::chrono::steady_clock::duration hold_limit_of(const config& c)
{
    constexpr auto most = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::duration::max() / 2);
    const int64_t waits = int64_t{ c.retransmission_retry_limit } + 1;
    const int64_t doubling = std::min<int64_t>(waits, c.max_backoff_doublings);
    const auto first = static_cast<int64_t>(uint64_t{ 1 } << static_cast<uint64_t>(doubling)); // the doubling waits and one
    const int64_t units = first - 1 + ((waits - doubling) * int64_t{ backoff_factor(c.max_backoff_doublings) });
    const auto base = c.packet_retransmission_timeout;
    return base > most / units ? most : base * units;
}

} // namespace

mdp_peer::mdp_peer(peer_id own_id,
                   endpoint remote,
                   const config& cfg,
                   std::shared_ptr<reassembly_budget> budget,
                   uint64_t incarnation,
                   recovery_set* of_instance) :
    id(own_id), addr(std::move(remote)), created_ns(to_ns(std::chrono::steady_clock::now())),
    latency(cfg.latency_histograms ? std::make_unique<latency_set>() : nullptr),
    recovery(cfg.recovery_histograms ? std::make_unique<recovery_set>() : nullptr), instance_recovery(of_instance),
    swin(sender_params(cfg)), rwin(receiver_params(cfg, std::move(budget))), hold_limit(hold_limit_of(cfg)), my_inc(incarnation)
{
    if (recovery && (instance_recovery != nullptr)) {
        tap = std::make_unique<recovery_tap>(*recovery, *instance_recovery);
        swin.set_observer(tap.get());
    }
}

template<class Due>
void mdp_peer::end_queued(message_status status,
                          sender_window::event_kind kind,
                          std::vector<sender_window::event>& events,
                          Due due)
{
    while (!out_queue.empty() && due(out_queue.front())) {
        const queued_message m = pop_queued();
        swin.skip(m.id);
        set_state(m.id, message_status::queued, status);
        events.push_back({ .kind = kind, .id = m.id, .queued_at = m.queued_at, .first_tx = {}, .size = m.payload->size() });
    }
}

void mdp_peer::drop_run_state(std::vector<sender_window::event>& events)
{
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
        if (!established) {
            confirmed_at = std::chrono::steady_clock::now();
        }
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
    std::scoped_lock lock(mtx);
    auto a = swin.abandon_all(std::chrono::steady_clock::now(), sender_window::event_kind::datagram_exceeds_mtu);
    apply(a.events);
    events.insert(events.end(), a.events.begin(), a.events.end());
    backlog.clear();
    end_queued(message_status::datagram_exceeds_mtu,
               sender_window::event_kind::datagram_exceeds_mtu,
               events,
               [](const queued_message&) { return true; });
    return first;
}

void mdp_peer::reset_run(uint64_t candidate_incarnation, std::vector<sender_window::event>& events)
{
    std::scoped_lock lock(mtx);
    my_inc = wire::next_incarnation(candidate_incarnation, my_inc);
    drop_run_state(events);
}

mdp_peer::enqueue_result mdp_peer::enqueue(payload_ptr payload, size_t max_messages, size_t max_tracked, msg_id& id_out)
{
    std::scoped_lock lock(mtx);
    if (evicted) {
        return enqueue_result::evicted;
    }
    // refuse_path() sets the flag and then ends the queue under this lock: a message queued here with the flag clear is ended
    // by it, one queued after it would never be.
    if (mtu_refused.load(std::memory_order_relaxed)) {
        return enqueue_result::path_refused;
    }
    if (out_queue.size() + swin.pending() >= max_messages) {
        return enqueue_result::full;
    }
    if (last_id + 1 > wire::id_limit) {
        id_exhausted.store(true);
        return enqueue_result::exhausted;
    }
    id_out = ++last_id;
    if (!swin.is_multipart(payload->size())) {
        queued_single++;
    }
    out_queue.push_back({ .id = id_out, .payload = std::move(payload), .queued_at = std::chrono::steady_clock::now() });
    tracked.push_back(message_status::queued);
    while (tracked.size() > max_tracked) {
        tracked.pop_front();
        tracked_base++;
    }
    return enqueue_result::ok;
}

void mdp_peer::set_state(msg_id message, message_status from, message_status to)
{
    if (message >= tracked_base && message - tracked_base < tracked.size()) {
        auto& st = tracked[message - tracked_base];
        if (st == from) {
            st = to;
        }
    }
}

void mdp_peer::apply(const std::vector<sender_window::event>& events)
{
    for (const auto& e : events) {
        switch (e.kind) {
            case sender_window::event_kind::delivered:
                set_state(e.id, message_status::sent, message_status::delivered);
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
        }
    }
}

bool mdp_peer::end_unsendable(time_point now, size_t max_in_flight, std::vector<sender_window::event>& events)
{
    // The peer is closing: what is queued for it is not sent, it ends refused (known not delivered).
    end_queued(message_status::refused_by_peer,
               sender_window::event_kind::refused_by_peer,
               events,
               [this](const queued_message&) { return closing; });
    // Data wait until the peer has answered our incarnation; a message that waits for as long as the retransmissions of a
    // sent one would take ends like it. So do the messages that a limit in flight leaves queued behind a peer that has
    // confirmed nothing for that long: they would follow one limit at a time, each after the retransmissions of the last.
    if (!established || (max_in_flight != 0 && confirmed_at + hold_limit <= now)) {
        end_queued(message_status::timed_out, sender_window::event_kind::timeout, events, [&](const queued_message& m) {
            return m.queued_at + hold_limit <= now;
        });
    }
    return established;
}

size_t mdp_peer::send_backlog(size_t room, std::vector<tx_item>& items)
{
    while (room > 0 && !backlog.empty()) {
        auto& t = backlog.front();
        // An early retransmission was put here by the receiver thread: it may have been confirmed since.
        if (!t.early || (t.multipart ? swin.block_wanted(t.id, t.block) : swin.single_wanted(t.id))) {
            items.push_back({
                .id = t.id,
                .payload = std::move(t.payload),
                .retransmission = true,
                .multipart = t.multipart,
                .block = t.block,
                .early = t.early,
            });
            room--;
        }
        backlog.pop_front();
    }
    return room;
}

void mdp_peer::keep_within_flight(const round_limits& limits, size_t& room, size_t& block_reserve)
{
    if (limits.max_in_flight == 0) {
        return;
    }
    const size_t used = swin.in_flight();
    const size_t places = used < limits.max_in_flight ? limits.max_in_flight - used : 0;
    if (places >= room) {
        return;
    }
    room = places;
    // The blocks' share of fewer places than a round, the fraction kept for the next time: with one free place the queued
    // message and the block take turns.
    const size_t owed = (room * limits.block_share_percent) + block_share_carry;
    block_reserve = owed / percent;
    block_share_carry = owed % percent;
}

void mdp_peer::collect_tx(time_point now,
                          const round_limits& limits,
                          std::vector<tx_item>& items,
                          std::vector<sender_window::event>& events)
{
    std::scoped_lock lock(mtx);
    if (!end_unsendable(now, limits.max_in_flight, events)) {
        return;
    }
    auto a = swin.poll(now);
    for (auto& t : a.retransmit) {
        // cppcheck-suppress useStlAlgorithm ; on the data path, written as the loops beside it
        backlog.push_back(std::move(t));
    }
    apply(a.events);
    events.insert(events.end(), a.events.begin(), a.events.end());

    size_t room = send_backlog(limits.room, items);
    size_t block_reserve = limits.block_reserve;
    const auto add_blocks = [&](sender_window::actions& t) {
        apply(t.events);
        events.insert(events.end(), t.events.begin(), t.events.end());
        for (auto& x : t.retransmit) {
            items.push_back({
                .id = x.id,
                .payload = std::move(x.payload),
                .retransmission = x.attempt > 0,
                .multipart = true,
                .block = x.block,
            });
            room--;
        }
        return !t.retransmit.empty();
    };
    // Blocks whose own deadline passed go first, whatever waits.
    auto due = swin.take(now, room, 0);
    add_blocks(due);
    // What follows are first transmissions: each takes a place in flight.
    keep_within_flight(limits, room, block_reserve);
    // Then the queued messages in order, started while more than the blocks' share of the room is left; then the
    // blocks never sent; once those are all out the queue goes on with the room left.
    bool moved = true;
    while (moved && room > 0) {
        moved = false;
        while (room > 0 && !out_queue.empty() && swin.last_sent() - swin.watermark() < limits.max_span) {
            const bool single = !swin.is_multipart(out_queue.front().payload->size());
            if (swin.blocks_waiting() && (single ? room <= block_reserve : queued_single == 0)) {
                break;
            }
            queued_message m = pop_queued();
            swin.on_sent(m.id, m.payload, now, m.queued_at);
            set_state(m.id, message_status::queued, message_status::sent);
            moved = true;
            if (single) {
                items.push_back({ .id = m.id, .payload = std::move(m.payload), .retransmission = false });
                room--;
            }
        }
        if (room > 0 && swin.blocks_waiting()) {
            auto t = swin.take(now, room);
            moved = add_blocks(t) || moved;
        }
    }
}

mdp_peer::queued_message mdp_peer::pop_queued()
{
    queued_message m = std::move(out_queue.front());
    out_queue.pop_front();
    if (!swin.is_multipart(m.payload->size())) {
        queued_single--;
    }
    return m;
}

mdp_peer::closing_notice mdp_peer::on_closing_notice(const observation& o, std::span<const uint64_t> ids, time_point now)
{
    std::scoped_lock lock(mtx);
    closing_notice notice;
    notice.first = !closing;
    closing = true;
    if (o.answered) {
        notice.actions = swin.refuse(ids, now);
        apply(notice.actions.events);
    }
    return notice;
}

sender_window::actions mdp_peer::on_entries(std::span<const uint64_t> entries, time_point now)
{
    std::scoped_lock lock(mtx);
    auto a = swin.on_entries(entries, now);
    apply(a.events);
    if (!a.events.empty()) {
        confirmed_at = now;
    }
    std::ranges::move(a.retransmit, std::back_inserter(backlog));
    a.retransmit.clear();
    return a;
}

uint64_t mdp_peer::block_count(msg_id message)
{
    std::scoped_lock lock(mtx);
    return swin.block_count(message);
}

sender_window::actions mdp_peer::on_block_entry(const wire::entry_view& e, time_point now)
{
    std::scoped_lock lock(mtx);
    auto a = swin.on_block_entry(e.id, e.bits, now);
    apply(a.events);
    if (a.ignored_entries == 0) {
        confirmed_at = now;
    }
    std::ranges::move(a.retransmit, std::back_inserter(backlog));
    a.retransmit.clear();
    return a;
}

uint64_t mdp_peer::take_anomalies()
{
    std::scoped_lock lock(mtx);
    const uint64_t n = swin.anomalies() - anomalies_reported;
    anomalies_reported = swin.anomalies();
    return n;
}

message_status mdp_peer::state_of(msg_id message)
{
    std::scoped_lock lock(mtx);
    if (message >= tracked_base && message - tracked_base < tracked.size()) {
        return tracked[message - tracked_base];
    }
    return message_status::unknown;
}

std::vector<message_info> mdp_peer::states()
{
    std::scoped_lock lock(mtx);
    std::vector<message_info> r;
    r.reserve(tracked.size());
    for (size_t i = 0; i < tracked.size(); i++) {
        r.push_back({ .id = tracked_base + i, .status = tracked[i] });
    }
    return r;
}

bool mdp_peer::evict_if_idle(std::chrono::steady_clock::time_point now, std::chrono::milliseconds silence)
{
    if (pinned.load(std::memory_order_relaxed) || blacklisted.load(std::memory_order_relaxed)) {
        return false;
    }
    const int64_t last = std::max(last_rx_ns.load(std::memory_order_relaxed), created_ns);
    if (to_ns(now) - last < std::chrono::duration_cast<std::chrono::nanoseconds>(silence).count()) {
        return false;
    }
    std::scoped_lock lock(mtx);
    // Pinned and blacklisted are read again: both are set under mtx.
    if (pinned.load(std::memory_order_relaxed) || blacklisted.load(std::memory_order_relaxed) || !out_queue.empty() ||
        !backlog.empty() || !swin.empty() || !rwin.empty() || delivery_queue_length.load(std::memory_order_relaxed) != 0) {
        return false;
    }
    evicted = true;
    return true;
}

peer_stats mdp_peer::stats_snapshot()
{
    peer_stats s;
    s.id = id;
    s.address = to_string(addr);
    s.counters = ctrs.load();
    if (latency) {
        s.latency = latency->summary();
    }
    if (recovery) {
        s.recovery = recovery->summary();
    }
    {
        std::scoped_lock lock(mtx);
        s.gauges.pending_transmissions = swin.pending();
        s.gauges.pending_confirmations = rwin.confirmed();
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

std::vector<std::shared_ptr<mdp_peer>> peer_table::get_all_peers() const
{
    std::vector<std::shared_ptr<mdp_peer>> all_peers;

    std::scoped_lock lock(peer_mutex_);
    std::ranges::transform(peer_by_id_, std::back_inserter(all_peers), [](const auto& p) { return p.second; });

    return all_peers;
}

std::shared_ptr<mdp_peer> peer_table::get_peer_by_id(peer_id id) const
{
    std::scoped_lock lock(peer_mutex_);
    const auto it = peer_by_id_.find(id);
    return it == peer_by_id_.end() ? nullptr : it->second;
}

std::shared_ptr<mdp_peer> peer_table::get_peer_by_addr(const endpoint& addr) const
{
    std::scoped_lock lock(peer_mutex_);
    const auto it = peer_by_addr_.find(addr);
    return it == peer_by_addr_.end() ? nullptr : it->second;
}

peer_table::lookup peer_table::get_or_create_peer(const endpoint& addr, const std::function<void(mdp_peer&)>& prepare)
{
    std::scoped_lock lock(peer_mutex_);
    const auto it = peer_by_addr_.find(addr);
    if (it != peer_by_addr_.end()) {
        return { .peer = it->second, .created = false };
    }
    auto peer = std::make_shared<mdp_peer>(last_peer_id_++, addr, cfg_, budget_, incarnation_, recovery_);
    if (prepare) {
        prepare(*peer);
    }
    peer_by_addr_.emplace(addr, peer);
    peer_by_id_.emplace(peer->id, peer);
    return { .peer = peer, .created = true };
}

void peer_table::erase(const std::shared_ptr<mdp_peer>& peer)
{
    std::scoped_lock lock(peer_mutex_);
    peer_by_addr_.erase(peer->addr);
    peer_by_id_.erase(peer->id);
}

size_t peer_table::size() const
{
    std::scoped_lock lock(peer_mutex_);
    return peer_by_addr_.size();
}

} // namespace mdp
