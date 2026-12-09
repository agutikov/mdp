#include "peer.h"

#include "payload_copy.h"

#include "block_list.h"
#include "function_ref.h"
#include "mdp/batch.h"
#include "mdp/config.h"
#include "mdp/messages.h"
#include "mdp/stats.h"
#include "memory.h"
#include "receiver_window.h"
#include "sender_window.h"
#include "timing.h"
#include "wire.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <limits>
#include <memory>
#include <memory_resource>
#include <mutex>
#include <new>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace mdp {

namespace {

constexpr size_t percent = 100;

sender_window::params sender_params(const config& c, const peer_environment& env, std::pmr::memory_resource* nodes)
{
    sender_window::params p;
    p.retransmission_timeout = c.packet_retransmission_timeout;
    p.max_retries = c.retransmission_retry_limit;
    p.max_backoff_doublings = c.max_backoff_doublings;
    p.block_size = c.block_size;
    p.id_span = std::min<size_t>(c.max_enqueued_packets, env.plan.span);
    p.early_distance = c.early_retransmission_distance;
    p.memory = { .nodes = nodes, .large = &env.large, .eager = true };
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

receiver_window::params receiver_params(const config& c,
                                        std::shared_ptr<reassembly_budget> budget,
                                        const peer_environment& env,
                                        std::pmr::memory_resource* nodes)
{
    receiver_window::params p;
    p.delay = c.peer_heartbeat_delay;
    p.repeat_delay = c.confirmation_repeat_base();
    p.max_backoff_doublings = c.max_backoff_doublings;
    p.id_span = std::min<size_t>(c.max_enqueued_packets, env.plan.span);
    p.max_message_size = c.max_message_size;
    p.block_size = c.block_size;
    p.reassembly_timeout = c.reassembly_timeout;
    p.report_blocks = report_count(c);
    p.budget = std::move(budget);
    p.placed_bytes = &env.copied_placed;
    p.memory = { .nodes = nodes, .large = &env.large, .blocks = &env.reassembly_blocks, .eager = true };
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
                   recovery_set* of_instance,
                   const peer_environment& env) :
    memory(env.units, cfg.max_peers), id(own_id), addr(std::move(remote)), created_ns(to_ns(std::chrono::steady_clock::now())),
    latency(cfg.latency_histograms ? make_pmr<latency_set>(memory.resource()) : pmr_ptr<latency_set>{}),
    recovery(cfg.recovery_histograms ? make_pmr<recovery_set>(memory.resource()) : pmr_ptr<recovery_set>{}),
    instance_recovery(of_instance), large(&env.large), send_blocks(env.send_blocks), block_bytes(cfg.block_size),
    copied_in_retired(env.copied_in_retired), send_queue(memory.resource(), cfg.max_enqueued_messages),
    sent_states(cfg.max_tracked_messages, memory.resource()), slots(env.slots, cfg.max_enqueued_messages, memory.resource()),
    out_queue(memory.resource(), cfg.max_enqueued_messages), swin(sender_params(cfg, env, memory.resource())),
    backlog(memory.resource(), env.plan.span), window_actions(memory.resource()), notice_actions(memory.resource()),
    rwin(receiver_params(cfg, std::move(budget), env, memory.resource())), hold_limit(hold_limit_of(cfg)), my_inc(incarnation),
    completions(memory.resource(), cfg.max_enqueued_messages)
{
    window_actions.retransmit.reserve(env.plan.span);
    window_actions.events.reserve(env.plan.span);
    notice_actions.events.reserve(cfg.block_size / wire::word_bytes);
    if (recovery && (instance_recovery != nullptr)) {
        tap = make_pmr<recovery_tap>(memory.resource(), *recovery, *instance_recovery);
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
        sent_states.change(m.id, message_status::queued, status);
        events.push_back(
            { .kind = kind, .id = m.id, .queued_at = m.queued_at, .first_tx = {}, .size = m.size, .batch = m.batch });
        if (m.slot != nullptr) {
            slots.give(m.slot);
        }
        ends(1);
    }
}

void mdp_peer::drop_run_state(std::vector<sender_window::event>& events)
{
    window_actions.clear();
    swin.abandon_all(std::chrono::steady_clock::now(), sender_window::event_kind::peer_restarted, window_actions);
    apply(window_actions.events);
    events.insert(events.end(), window_actions.events.begin(), window_actions.events.end());
    backlog.clear();
    rwin.reset();
    max_id_seen = 0;
    stale_seen = 0;
    stale_warn_at = 1;
    established = false;
    closing = false;
    hello_due.store(true, std::memory_order_relaxed);
}

void mdp_peer::release_messages()
{
    std::vector<sender_window::event> events;
    take_send_queue();
    drop_run_state(events);
    end_queued(message_status::refused_by_peer, sender_window::event_kind::refused_by_peer, events, [](const queued_message&) {
        return true;
    });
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
    {
        // A send() that tested the flag before it was set has queued by the time the lock is had; a later one sees it.
        std::scoped_lock lock(mtx);
    }
    take_send_queue();
    window_actions.clear();
    swin.abandon_all(std::chrono::steady_clock::now(), sender_window::event_kind::datagram_exceeds_mtu, window_actions);
    apply(window_actions.events);
    events.insert(events.end(), window_actions.events.begin(), window_actions.events.end());
    backlog.clear();
    end_queued(message_status::datagram_exceeds_mtu,
               sender_window::event_kind::datagram_exceeds_mtu,
               events,
               [](const queued_message&) { return true; });
    return first;
}

void mdp_peer::reset_run(uint64_t candidate_incarnation, std::vector<sender_window::event>& events)
{
    my_inc = wire::next_incarnation(candidate_incarnation, my_inc);
    drop_run_state(events);
}

mdp_peer::enqueue_result mdp_peer::enqueue(std::span<const std::byte> payload,
                                           const payload_ptr& whole,
                                           size_t max_messages,
                                           msg_id& id_out)
{
    std::scoped_lock lock(mtx);
    if (evicted) {
        return enqueue_result::evicted;
    }
    if (sealed) {
        return enqueue_result::sealed;
    }
    // refuse_path() sets the flag and then ends the queue under this lock: a message queued here with the flag clear is ended
    // by it, one queued after it would never be.
    if (mtu_refused.load(std::memory_order_relaxed)) {
        return enqueue_result::path_refused;
    }
    if (accepted - ended.load(std::memory_order_acquire) + claimed >= max_messages) {
        return enqueue_result::full;
    }
    if (last_id + 1 > wire::id_limit) {
        id_exhausted.store(true);
        return enqueue_result::exhausted;
    }
    queued_message m;
    m.size = static_cast<uint32_t>(payload.size());
    if (swin.is_multipart(payload.size())) {
        m.whole = whole;
        try {
            m.blocks = make_block_state(payload.size(), block_bytes, large);
        } catch (const std::bad_alloc&) {
            return enqueue_result::no_memory;
        }
    } else {
        // None is free while a round of sends holds back the slots that ended in it: the queue is then as good as full.
        m.slot = slots.take();
        if (m.slot == nullptr) {
            return enqueue_result::full;
        }
        copy_payload(copied_in, payload, m.slot);
    }
    id_out = ++last_id;
    accepted++;
    sent_states.queued(id_out);
    m.id = id_out;
    m.queued_at = std::chrono::steady_clock::now();
    [[maybe_unused]] const bool pushed = send_queue.push(std::move(m)); // as many places as messages may be queued
    return enqueue_result::ok;
}

send_status mdp_peer::claim(std::vector<send_slot>& held, size_t first, size_t want, size_t max_messages)
{
    std::scoped_lock lock(mtx);
    if (sealed) {
        return send_status::stopped;
    }
    if (mtu_refused.load(std::memory_order_relaxed)) {
        return send_status::datagram_exceeds_mtu;
    }
    // Both counts with the slots held already.
    const uint64_t taken = claimed + std::max<uint64_t>(accepted - ended.load(std::memory_order_acquire), committed - reported);
    size_t room = taken < max_messages ? static_cast<size_t>(max_messages - taken) : 0;
    while (held.size() - first < want && room > 0) {
        std::byte* const slot = slots.take();
        if (slot == nullptr) { // a round of sends holds back the slots that ended in it
            break;
        }
        held.push_back({ .data = slot, .size = 0 });
        claimed++;
        room--;
    }
    return held.size() == first ? send_status::queue_full : send_status::ok;
}

commit_result mdp_peer::commit(std::span<const send_slot> held, size_t n, size_t capacity)
{
    commit_result r;
    std::scoped_lock lock(mtx);
    if (sealed) {
        r.status = send_status::stopped;
        return r;
    }
    // As in enqueue(): a message queued here with the flag clear is ended by refuse_path().
    if (mtu_refused.load(std::memory_order_relaxed)) {
        r.status = send_status::datagram_exceeds_mtu;
        return r;
    }
    const auto now = std::chrono::steady_clock::now(); // one for the batch
    for (const send_slot& s : held.first(n)) {
        if (s.size == 0) {
            r.status = send_status::empty_message;
            break;
        }
        if (s.size > capacity) {
            r.status = send_status::message_too_large;
            break;
        }
        if (last_id + 1 > wire::id_limit) {
            id_exhausted.store(true);
            r.status = send_status::id_space_exhausted;
            break;
        }
        const msg_id next = ++last_id;
        if (r.count++ == 0) {
            r.first = next;
        }
        sent_states.queued(next);
        [[maybe_unused]] const bool pushed = send_queue.push(
            { .id = next, .slot = s.data, .size = s.size, .batch = true, .whole = {}, .queued_at = now, .blocks = {} });
    }
    accepted += r.count;
    committed += r.count;
    claimed -= r.count;
    return r;
}

send_status mdp_peer::claim_message(std::byte** slot, size_t max_messages)
{
    std::scoped_lock lock(mtx);
    if (sealed) {
        return send_status::stopped;
    }
    if (mtu_refused.load(std::memory_order_relaxed)) {
        return send_status::datagram_exceeds_mtu;
    }
    // Both counts with the claims held already, as claim() has it.
    const uint64_t taken = claimed + std::max<uint64_t>(accepted - ended.load(std::memory_order_acquire), committed - reported);
    if (taken >= max_messages) {
        return send_status::queue_full;
    }
    if (slot != nullptr) {
        *slot = slots.take();
        if (*slot == nullptr) { // a round of sends holds back the slots that ended in it
            return send_status::queue_full;
        }
    }
    claimed++;
    return send_status::ok;
}

void mdp_peer::drop_claim(std::byte* slot)
{
    std::scoped_lock lock(mtx);
    if (slot != nullptr) {
        slots.put_back(slot);
    }
    claimed--;
}

commit_result mdp_peer::commit_blocks(const std::shared_ptr<block_list>& list, uint64_t bytes)
{
    commit_result r;
    std::scoped_lock lock(mtx);
    if (sealed) {
        r.status = send_status::stopped;
        return r;
    }
    // As in enqueue(): a message queued here with the flag clear is ended by refuse_path().
    if (mtu_refused.load(std::memory_order_relaxed)) {
        r.status = send_status::datagram_exceeds_mtu;
        return r;
    }
    if (last_id + 1 > wire::id_limit) {
        id_exhausted.store(true);
        r.status = send_status::id_space_exhausted;
        return r;
    }
    if (bytes < list->size()) { // the message is shorter than was claimed: the blocks it does not need go back now
        list->shrink(bytes);
    }
    queued_message m;
    m.size = static_cast<uint32_t>(list->size());
    m.batch = true;
    m.whole = list;
    try {
        m.blocks = make_block_state(list->size(), block_bytes, large);
    } catch (const std::bad_alloc&) { // the heap of the records has no room: as the memory being full
        r.status = send_status::queue_full;
        return r;
    }
    m.id = ++last_id;
    m.queued_at = std::chrono::steady_clock::now();
    sent_states.queued(m.id);
    r.first = m.id;
    r.count = 1;
    [[maybe_unused]] const bool pushed = send_queue.push(std::move(m)); // as many places as messages may be queued
    accepted++;
    committed++;
    claimed--;
    return r;
}

void mdp_peer::close_sender(std::span<const send_slot> held)
{
    std::scoped_lock lock(mtx);
    for (const send_slot& s : held) {
        slots.put_back(s.data);
    }
    claimed -= held.size();
    sender_open = false;
}

void mdp_peer::take_send_queue()
{
    while (queued_message* m = send_queue.front()) {
        if (!swin.is_multipart(m->size)) {
            queued_single++;
        }
        // As many places as messages: a message is in one of the two queues, or in neither
        [[maybe_unused]] const bool pushed = out_queue.push_back(std::move(*m));
        send_queue.pop();
    }
}

void mdp_peer::apply(std::span<const sender_window::event> events)
{
    // The slots first: send() looks for one once the count says there is room.
    for (const auto& e : events) {
        if (e.lent != nullptr) {
            // NOLINTNEXTLINE(cppcoreguidelines-pro-type-const-cast): the window only read what it was lent
            slots.give(const_cast<std::byte*>(e.lent));
        }
    }
    ends(events.size());
    for (const auto& e : events) {
        switch (e.kind) {
            case sender_window::event_kind::delivered:
                sent_states.change(e.id, message_status::sent, message_status::delivered);
                break;
            case sender_window::event_kind::timeout:
                sent_states.change(e.id, message_status::sent, message_status::timed_out);
                break;
            case sender_window::event_kind::peer_restarted:
                sent_states.change(e.id, message_status::sent, message_status::peer_restarted);
                break;
            case sender_window::event_kind::datagram_exceeds_mtu:
                sent_states.change(e.id, message_status::sent, message_status::datagram_exceeds_mtu);
                break;
            case sender_window::event_kind::refused_by_peer:
                sent_states.change(e.id, message_status::sent, message_status::refused_by_peer);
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

size_t mdp_peer::send_backlog(time_point now, size_t room, std::vector<tx_item>& items)
{
    while (room > 0 && !backlog.empty()) {
        auto& t = backlog.front();
        // A message whose bytes are in its slot is looked up now: it may have ended since it was put here, and its slot
        // holds another message's bytes then.
        const std::span<const std::byte> lent = t.payload ? std::span<const std::byte>{} : swin.lent(t.id);
        // An early retransmission was put here when a confirmation arrived: it may have been confirmed since.
        if ((t.payload || !lent.empty()) && (!t.early || swin.take_early(t, now))) {
            items.push_back({
                .id = t.id,
                // NOLINTNEXTLINE(cppcoreguidelines-pro-type-const-cast): the slot, whose head room the header goes into
                .slot = const_cast<std::byte*>(lent.data()),
                .size = static_cast<uint32_t>(t.payload ? t.payload->size() : lent.size()),
                .whole = std::move(t.payload),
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
    take_send_queue();
    if (!end_unsendable(now, limits.max_in_flight, events)) {
        return;
    }
    window_actions.clear();
    swin.poll(now, window_actions);
    to_backlog();
    apply(window_actions.events);
    events.insert(events.end(), window_actions.events.begin(), window_actions.events.end());

    size_t room = send_backlog(now, limits.room, items);
    size_t block_reserve = limits.block_reserve;
    const auto add_blocks = [&](sender_window::actions& t) {
        apply(t.events);
        events.insert(events.end(), t.events.begin(), t.events.end());
        for (auto& x : t.retransmit) {
            items.push_back({
                .id = x.id,
                .size = static_cast<uint32_t>(x.payload->size()),
                .whole = std::move(x.payload),
                .retransmission = x.attempt > 0,
                .multipart = true,
                .block = x.block,
            });
            room--;
        }
        return !t.retransmit.empty();
    };
    // Blocks whose own deadline passed go first, whatever waits.
    window_actions.clear();
    swin.take(now, room, 0, window_actions);
    add_blocks(window_actions);
    // What follows are first transmissions: each takes a place in flight.
    keep_within_flight(limits, room, block_reserve);
    // Then the queued messages in order, started while more than the blocks' share of the room is left; then the
    // blocks never sent; once those are all out the queue goes on with the room left.
    bool moved = true;
    while (moved && room > 0) {
        moved = false;
        while (room > 0 && !out_queue.empty() && swin.last_sent() - swin.watermark() < limits.max_span) {
            const bool single = !swin.is_multipart(out_queue.front().size);
            if (swin.blocks_waiting() && (single ? room <= block_reserve : queued_single == 0)) {
                break;
            }
            queued_message m = pop_queued();
            if (single) {
                swin.on_lent(m.id, { m.slot, m.size }, now, m.queued_at, m.batch);
                items.push_back({ .id = m.id, .slot = m.slot, .size = m.size, .whole = {}, .retransmission = false });
                room--;
            } else {
                swin.on_sent(m.id, std::move(m.whole), now, m.queued_at, std::move(m.blocks), m.batch);
            }
            sent_states.change(m.id, message_status::queued, message_status::sent);
            moved = true;
        }
        if (room > 0 && swin.blocks_waiting()) {
            window_actions.clear();
            swin.take(now, room, std::numeric_limits<size_t>::max(), window_actions);
            moved = add_blocks(window_actions) || moved;
        }
    }
}

mdp_peer::queued_message mdp_peer::pop_queued()
{
    queued_message m = std::move(out_queue.front());
    out_queue.pop_front();
    if (!swin.is_multipart(m.size)) {
        queued_single--;
    }
    return m;
}

mdp_peer::closing_notice mdp_peer::on_closing_notice(const observation& o, std::span<const uint64_t> ids, time_point now)
{
    closing_notice notice;
    notice.first = !closing;
    closing = true;
    if (o.answered) {
        notice_actions.clear();
        swin.refuse(ids, now, notice_actions);
        apply(notice_actions.events);
        notice.actions = &notice_actions;
    }
    return notice;
}

const sender_window::actions& mdp_peer::on_entries(std::span<const uint64_t> entries, time_point now)
{
    window_actions.clear();
    swin.on_entries(entries, now, window_actions);
    apply(window_actions.events);
    if (!window_actions.events.empty()) {
        confirmed_at = now;
    }
    to_backlog();
    return window_actions;
}

uint64_t mdp_peer::block_count(msg_id message) const
{
    return swin.block_count(message);
}

const sender_window::actions& mdp_peer::on_block_entry(const wire::entry_view& e, time_point now)
{
    window_actions.clear();
    swin.on_block_entry(e.id, e.bits, now, window_actions);
    apply(window_actions.events);
    if (window_actions.ignored_entries == 0) {
        confirmed_at = now;
    }
    to_backlog();
    return window_actions;
}

void mdp_peer::to_backlog()
{
    for (auto& t : window_actions.retransmit) {
        if (!backlog.push_back(std::move(t))) {
            backlog_dropped++;
        }
    }
    window_actions.retransmit.clear();
}

uint64_t mdp_peer::take_anomalies()
{
    const uint64_t n = swin.anomalies() - anomalies_reported;
    anomalies_reported = swin.anomalies();
    return n;
}

std::vector<message_info> mdp_peer::states() const
{
    const auto [first, last] = sent_states.range();
    std::vector<message_info> r;
    r.reserve(last >= first ? last - first + 1 : 0);
    for (msg_id i = first; i <= last; i++) {
        r.push_back({ .id = i, .status = sent_states.get(i) });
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
    if (pinned.load(std::memory_order_relaxed) || blacklisted.load(std::memory_order_relaxed) || sender_open ||
        holds_unsent() || !swin.empty() || !rwin.empty() || delivery_queue_length() != 0) {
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
    s.gauges.pending_transmissions = swin.pending();
    s.gauges.pending_confirmations = rwin.confirmed();
    s.gauges.incomplete_messages = rwin.incomplete();
    s.gauges.reassembly_bytes = rwin.reassembly_bytes();
    s.ccmid = swin.watermark();
    s.pccmid = rwin.pccmid();
    s.path_mtu = path_mtu.load(std::memory_order_relaxed);
    s.mtu_refused = mtu_refused.load(std::memory_order_relaxed) ? 1 : 0;
    s.gauges.delivery_queue_length = delivery_queue_length();
    return s;
}

std::vector<std::shared_ptr<mdp_peer>> peer_table::get_all_peers() const
{
    std::vector<std::shared_ptr<mdp_peer>> all_peers;
    get_all_peers(all_peers);
    return all_peers;
}

void peer_table::get_all_peers(std::vector<std::shared_ptr<mdp_peer>>& out) const
{
    out.clear();
    std::scoped_lock lock(peer_mutex_);
    std::ranges::transform(peer_by_id_, std::back_inserter(out), [](const auto& p) { return p.second; });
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

peer_table::lookup peer_table::get_or_create_peer(const endpoint& addr, function_ref<void(mdp_peer&)> prepare)
{
    std::scoped_lock lock(peer_mutex_);
    const auto it = peer_by_addr_.find(addr);
    if (it != peer_by_addr_.end()) {
        return { .peer = it->second, .created = false };
    }
    std::shared_ptr<mdp_peer> peer;
    try {
        peer = std::allocate_shared<mdp_peer>(std::pmr::polymorphic_allocator<mdp_peer>(&env_.nodes),
                                              last_peer_id_,
                                              addr,
                                              cfg_,
                                              budget_,
                                              incarnation_,
                                              recovery_,
                                              env_);
    } catch (const std::bad_alloc&) {
        // The record or the nodes of the table had no room: the plan counts them for max_peers peers, so this is the limit
        throw peer_limit_error("mdp: no memory is free for another peer (max_peers " + std::to_string(cfg_.max_peers) + ")",
                               cfg_.max_peers);
    }
    last_peer_id_++;
    peer->sealed = sealed_;
    if (prepare) {
        prepare(*peer);
    }
    peer_by_addr_.emplace(addr, peer);
    peer_by_id_.emplace(peer->id, peer);
    generation_.fetch_add(1, std::memory_order_release);
    return { .peer = peer, .created = true };
}

void peer_table::erase(const std::shared_ptr<mdp_peer>& peer)
{
    std::scoped_lock lock(peer_mutex_);
    peer_by_addr_.erase(peer->addr);
    peer_by_id_.erase(peer->id);
    generation_.fetch_add(1, std::memory_order_release);
}

void peer_table::seal()
{
    {
        std::scoped_lock lock(peer_mutex_);
        sealed_ = true;
    }
    for (const auto& peer : get_all_peers()) {
        peer->seal();
    }
}

size_t peer_table::size() const
{
    std::scoped_lock lock(peer_mutex_);
    return peer_by_addr_.size();
}

} // namespace mdp
