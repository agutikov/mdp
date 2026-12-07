#include "sender_window.h"

#include "blocks.h"
#include "mdp/config.h"
#include "pending_store.h"
#include "wire.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <utility>

namespace mdp {

template<class Store>
typename basic_sender_window<Store>::event basic_sender_window<Store>::ended(event_kind kind, msg_id id, const entry& e)
{
    return {
        .kind = kind,
        .id = id,
        .queued_at = e.queued_at,
        .first_tx = e.first_tx,
        .size = e.payload->size(),
        .retries = e.blocks ? e.blocks->retries : e.attempts,
    };
}

template<class Store>
void basic_sender_window<Store>::note_retransmission(entry& e, time_point previous, bool first_of_datagram, time_point now)
{
    obs_->retransmission(now - previous);
    if (!first_of_datagram) {
        return;
    }
    // `previous` is the original transmission of a datagram that was lost, as far as the sender can tell.
    if (!e.retried) {
        e.retried = true;
        if (retried_pending_++ == 0) {
            episode_start_ = previous;
            episode_failed_ = false;
            return;
        }
    }
    episode_start_ = std::min(episode_start_, previous);
}

template<class Store>
void basic_sender_window<Store>::end_tracking(const entry& e, bool confirmed, time_point now)
{
    if (e.blocks) {
        for (uint32_t b = 0; b < e.blocks->next_new; b++) {
            obs_->block_retries(e.blocks->attempts[b]);
        }
    }
    if (!e.retried) {
        return;
    }
    episode_failed_ = episode_failed_ || !confirmed;
    if (--retried_pending_ == 0) {
        if (episode_failed_) {
            obs_->unrecovered();
        } else {
            obs_->recovered(now - episode_start_);
        }
        episode_failed_ = false;
    }
}

template<class Store>
void basic_sender_window<Store>::on_sent(msg_id id, payload_ptr payload, time_point now, time_point queued_at)
{
    if (id <= last_sent_) {
        anomalies_++;
        return;
    }
    last_sent_ = id;
    entry e;
    e.payload = std::move(payload);
    e.queued_at = queued_at;
    if (is_multipart(e.payload->size())) {
        auto b = std::make_unique<block_state>();
        b->count = static_cast<uint32_t>(blocks::block_count(e.payload->size(), params_.block_size));
        b->bits = buffer(wire::window_bytes(b->count));
        std::ranges::fill(b->bits.span(), std::byte{ 0 });
        b->attempts.assign(b->count, 0);
        b->deadline.assign(b->count, time_point{});
        e.blocks = std::move(b);
        emit_queue_.push_back(id);
        pending_.add(id, std::move(e));
        return;
    }
    // `now` is the start of the sender round; a message queued during the round has not waited for it.
    e.first_tx = std::max(now, queued_at);
    e.deadline = now + params_.retransmission_timeout;
    pending_.add(id, std::move(e));
    pending_.arm(id, *pending_.find(id));
}

template<class Store>
void basic_sender_window<Store>::erase_deadlines(msg_id id, entry& e)
{
    if (!e.blocks) {
        pending_.disarm(id, e);
        return;
    }
    block_state& m = *e.blocks;
    for (uint32_t b = 0; b < m.next_new; b++) {
        if (!blocks::bit_get(m.bits.cspan(), b)) {
            block_deadlines_.erase({ m.deadline[b], id, b });
        }
    }
}

template<class Store>
void basic_sender_window<Store>::abandon(msg_id id, time_point now, actions& a)
{
    entry& e = *pending_.find(id);
    erase_deadlines(id, e);
    a.events.push_back(ended(event_kind::timeout, id, e));
    if (obs_ != nullptr) {
        end_tracking(e, false, now);
    }
    pending_.erase(id);
}

template<class Store>
typename basic_sender_window<Store>::actions basic_sender_window<Store>::abandon_all(time_point now, event_kind pending_kind)
{
    actions a;
    pending_.for_each([&](msg_id id, const entry& e) {
        a.events.push_back(ended(pending_kind, id, e));
        if (obs_ != nullptr) {
            end_tracking(e, false, now);
        }
    });
    pending_.clear();
    block_deadlines_.clear();
    emit_queue_.clear();
    return a;
}

template<class Store>
bool basic_sender_window<Store>::block_wanted(msg_id id, uint32_t block) const
{
    const entry* e = pending_.find(id);
    if (e == nullptr || !e->blocks) {
        return false;
    }
    const block_state& m = *e->blocks;
    return block < m.count && !blocks::bit_get(m.bits.cspan(), block);
}

template<class Store>
size_t basic_sender_window<Store>::blocks_unsent() const
{
    size_t n = 0;
    pending_.for_each([&](msg_id /*id*/, const entry& e) {
        if (e.blocks) {
            n += e.blocks->count - e.blocks->next_new;
        }
    });
    return n;
}

template<class Store>
uint32_t basic_sender_window<Store>::block_count(msg_id id) const
{
    const entry* e = pending_.find(id);
    return e == nullptr || !e->blocks ? 0 : e->blocks->count;
}

template<class Store>
typename basic_sender_window<Store>::actions basic_sender_window<Store>::on_block_entry(msg_id id,
                                                                                        std::span<const std::byte> bits,
                                                                                        time_point now)
{
    actions a;
    const entry* e = pending_.find(id);
    if (e == nullptr || !e->blocks) {
        a.ignored_entries++;
        return a;
    }
    block_state& m = *e->blocks;
    if (bits.size() != wire::window_bytes(m.count)) {
        a.ignored_entries++;
        return a;
    }
    for (uint32_t b = 0; b < m.count; b++) {
        if (!blocks::bit_get(bits, b) || blocks::bit_get(m.bits.cspan(), b)) {
            continue;
        }
        if (b >= m.next_new) {
            a.ignored_entries++; // the peer claims a block we have not sent
            continue;
        }
        block_deadlines_.erase({ m.deadline[b], id, b });
        blocks::bit_set(m.bits.span(), b);
        m.confirmed++;
    }
    if (m.confirmed == m.count) {
        settle(id, now, a);
    }
    return a;
}

template<class Store>
bool basic_sender_window<Store>::blocks_waiting()
{
    while (!emit_queue_.empty()) {
        const entry* e = pending_.find(emit_queue_.front());
        if (e != nullptr && e->blocks->next_new < e->blocks->count) {
            return true;
        }
        emit_queue_.pop_front();
    }
    return false;
}

template<class Store>
typename basic_sender_window<Store>::actions basic_sender_window<Store>::take(time_point now, size_t max, size_t max_new)
{
    actions a;
    size_t budget = max;
    while (!block_deadlines_.empty() && std::get<0>(*block_deadlines_.begin()) <= now) {
        auto [dl, id, b] = *block_deadlines_.begin();
        entry& e = *pending_.find(id);
        block_state& m = *e.blocks;
        if (m.attempts[b] >= params_.max_retries) {
            abandon(id, now, a);
            continue;
        }
        if (budget == 0) {
            break;
        }
        block_deadlines_.erase(block_deadlines_.begin());
        const time_point previous = dl - backoff(params_.retransmission_timeout, m.attempts[b], params_.max_backoff_doublings);
        m.attempts[b]++;
        m.retries++;
        if (obs_ != nullptr) {
            note_retransmission(e, previous, m.attempts[b] == 1, now);
        }
        m.deadline[b] = now + backoff(params_.retransmission_timeout, m.attempts[b], params_.max_backoff_doublings);
        block_deadlines_.insert({ m.deadline[b], id, b });
        a.retransmit.push_back({ .id = id, .payload = e.payload, .attempt = m.attempts[b], .block = b, .multipart = true });
        budget--;
    }
    budget = std::min(budget, max_new);
    while (budget > 0 && blocks_waiting()) {
        const msg_id id = emit_queue_.front();
        entry& e = *pending_.find(id);
        block_state& m = *e.blocks;
        if (m.next_new == 0) {
            e.first_tx = std::max(now, e.queued_at);
        }
        const uint32_t b = m.next_new++;
        m.deadline[b] = now + params_.retransmission_timeout;
        block_deadlines_.insert({ m.deadline[b], id, b });
        a.retransmit.push_back({ .id = id, .payload = e.payload, .attempt = 0, .block = b, .multipart = true });
        budget--;
    }
    return a;
}

template<class Store>
void basic_sender_window<Store>::settle(msg_id id, time_point now, actions& a)
{
    entry& e = *pending_.find(id);
    erase_deadlines(id, e);
    a.events.push_back(ended(event_kind::delivered, id, e));
    if (obs_ != nullptr) {
        end_tracking(e, true, now);
    }
    pending_.erase(id);
}

template<class Store>
typename basic_sender_window<Store>::actions basic_sender_window<Store>::on_entries(std::span<const uint64_t> entries,
                                                                                    time_point now)
{
    actions a;
    for (const uint64_t word : entries) {
        const msg_id id = wire::entry_id(word);
        if (wire::entry_type(word) == wire::entry_received && pending_.find(id) != nullptr) {
            settle(id, now, a);
        } else {
            a.ignored_entries++;
        }
    }
    return a;
}

template<class Store>
typename basic_sender_window<Store>::actions basic_sender_window<Store>::refuse(std::span<const uint64_t> ids, time_point now)
{
    actions a;
    for (const uint64_t id : ids) {
        entry* e = pending_.find(id);
        if (e == nullptr) {
            a.ignored_entries++;
            continue;
        }
        erase_deadlines(id, *e);
        a.events.push_back(ended(event_kind::refused_by_peer, id, *e));
        if (obs_ != nullptr) {
            end_tracking(*e, false, now);
        }
        pending_.erase(id);
    }
    return a;
}

template<class Store>
typename basic_sender_window<Store>::actions basic_sender_window<Store>::poll(time_point now)
{
    actions a;
    for (sender_due due = pending_.earliest(); due && due->first <= now; due = pending_.earliest()) {
        const msg_id id = due->second;
        entry& e = *pending_.find(id);
        pending_.disarm(id, e);
        if (e.attempts >= params_.max_retries) {
            abandon(id, now, a);
            continue;
        }
        const time_point previous =
            e.deadline - backoff(params_.retransmission_timeout, e.attempts, params_.max_backoff_doublings);
        e.attempts++;
        if (obs_ != nullptr) {
            note_retransmission(e, previous, e.attempts == 1, now);
        }
        e.deadline = now + backoff(params_.retransmission_timeout, e.attempts, params_.max_backoff_doublings);
        pending_.arm(id, e);
        a.retransmit.push_back({ .id = id, .payload = e.payload, .attempt = e.attempts });
    }
    return a;
}

template<class Store>
uint64_t basic_sender_window<Store>::watermark()
{
    const uint64_t w = pending_.size() == 0 ? last_sent_ : pending_.oldest() - 1;
    if (w < watermark_) {
        anomalies_++;
        return watermark_;
    }
    watermark_ = w;
    return w;
}

template<class Store>
time_point basic_sender_window<Store>::next_deadline() const
{
    time_point t = time_point::max();
    if (const sender_due due = pending_.earliest()) {
        t = due->first;
    }
    if (!block_deadlines_.empty()) {
        t = std::min(t, std::get<0>(*block_deadlines_.begin()));
    }
    return t;
}

template class basic_sender_window<pending_map>;
template class basic_sender_window<pending_ring>;

} // namespace mdp
