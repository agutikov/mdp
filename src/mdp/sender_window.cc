#include "sender_window.h"

#include "blocks.h"
#include "mdp/config.h"
#include "wire.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <utility>

namespace mdp {

sender_window::event sender_window::ended(event_kind kind, msg_id id, const entry& e)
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

void sender_window::note_retransmission(entry& e, time_point previous, bool first_of_datagram, time_point now)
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

void sender_window::end_tracking(const entry& e, bool confirmed, time_point now)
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

void sender_window::on_sent(msg_id id, payload_ptr payload, time_point now, time_point queued_at)
{
    if (id <= last_sent_) {
        anomalies_++;
        return;
    }
    last_sent_ = id;
    entry e;
    e.payload = std::move(payload);
    e.queued_at = queued_at;
    // `now` is the start of the sender round; a message queued during the round has not waited for it.
    e.first_tx = std::max(now, queued_at);
    if (is_multipart(e.payload->size())) {
        auto b = std::make_unique<block_state>();
        b->count = static_cast<uint32_t>(blocks::block_count(e.payload->size(), params_.block_size));
        b->bits = buffer(wire::window_bytes(b->count));
        std::ranges::fill(b->bits.span(), std::byte{ 0 });
        b->attempts.assign(b->count, 0);
        b->deadline.assign(b->count, time_point{});
        e.blocks = std::move(b);
        emit_queue_.push_back(id);
        pending_.emplace(id, std::move(e));
        return;
    }
    e.deadline = now + params_.retransmission_timeout;
    by_deadline_.insert({ e.deadline, id });
    pending_.emplace(id, std::move(e));
}

void sender_window::erase_deadlines(msg_id id, entry& e)
{
    if (!e.blocks) {
        by_deadline_.erase({ e.deadline, id });
        return;
    }
    block_state& m = *e.blocks;
    for (uint32_t b = 0; b < m.next_new; b++) {
        if (!blocks::bit_get(m.bits.cspan(), b)) {
            block_deadlines_.erase({ m.deadline[b], id, b });
        }
    }
}

void sender_window::abandon(msg_id id, time_point now, actions& a)
{
    const auto it = pending_.find(id);
    erase_deadlines(id, it->second);
    a.events.push_back(ended(event_kind::timeout, id, it->second));
    if (obs_ != nullptr) {
        end_tracking(it->second, false, now);
    }
    pending_.erase(it);
}

sender_window::actions sender_window::abandon_all(time_point now, event_kind pending_kind)
{
    actions a;
    for (auto& [id, e] : pending_) {
        a.events.push_back(ended(pending_kind, id, e));
        if (obs_ != nullptr) {
            end_tracking(e, false, now);
        }
    }
    for (const auto& [id, deadline] : awaiting_) {
        a.events.push_back({ .kind = event_kind::delivery_timeout, .id = id });
    }
    pending_.clear();
    by_deadline_.clear();
    block_deadlines_.clear();
    emit_queue_.clear();
    awaiting_.clear();
    awaiting_by_deadline_.clear();
    return a;
}

bool sender_window::block_wanted(msg_id id, uint32_t block) const
{
    const auto it = pending_.find(id);
    if (it == pending_.end() || !it->second.blocks) {
        return false;
    }
    const block_state& m = *it->second.blocks;
    return block < m.count && !blocks::bit_get(m.bits.cspan(), block);
}

size_t sender_window::blocks_unsent() const
{
    size_t n = 0;
    for (const auto& [id, e] : pending_) {
        if (e.blocks) {
            n += e.blocks->count - e.blocks->next_new;
        }
    }
    return n;
}

uint32_t sender_window::block_count(msg_id id) const
{
    const auto it = pending_.find(id);
    return it == pending_.end() || !it->second.blocks ? 0 : it->second.blocks->count;
}

sender_window::actions sender_window::on_block_entry(msg_id id, std::span<const std::byte> bits, time_point now)
{
    actions a;
    const auto it = pending_.find(id);
    if (it == pending_.end() || !it->second.blocks) {
        a.ignored_entries++;
        return a;
    }
    block_state& m = *it->second.blocks;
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

sender_window::actions sender_window::take(time_point now, size_t max)
{
    actions a;
    size_t budget = max;
    while (!block_deadlines_.empty() && std::get<0>(*block_deadlines_.begin()) <= now) {
        auto [dl, id, b] = *block_deadlines_.begin();
        entry& e = pending_.find(id)->second;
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
    while (budget > 0 && !emit_queue_.empty()) {
        const auto it = pending_.find(emit_queue_.front());
        if (it == pending_.end() || it->second.blocks->next_new >= it->second.blocks->count) {
            emit_queue_.pop_front();
            continue;
        }
        block_state& m = *it->second.blocks;
        const uint32_t b = m.next_new++;
        m.deadline[b] = now + params_.retransmission_timeout;
        block_deadlines_.insert({ m.deadline[b], it->first, b });
        a.retransmit.push_back({ .id = it->first, .payload = it->second.payload, .attempt = 0, .block = b, .multipart = true });
        budget--;
    }
    return a;
}

void sender_window::settle(msg_id id, time_point now, actions& a)
{
    const auto it = pending_.find(id);
    erase_deadlines(id, it->second);
    a.events.push_back(ended(event_kind::received, id, it->second));
    if (obs_ != nullptr) {
        end_tracking(it->second, true, now);
    }
    pending_.erase(it);
    time_point d = now + params_.delivery_timeout;
    awaiting_.emplace(id, d);
    awaiting_by_deadline_.insert({ d, id });
}

sender_window::actions sender_window::on_entries(std::span<const uint64_t> entries, time_point now)
{
    actions a;
    for (const uint64_t word : entries) {
        const msg_id id = wire::entry_id(word);
        const uint8_t type = wire::entry_type(word);
        if (type == wire::entry_received) {
            if (pending_.contains(id)) {
                settle(id, now, a);
            } else {
                a.ignored_entries++;
            }
        } else if (type == wire::entry_delivered) {
            if (pending_.contains(id)) {
                settle(id, now, a); // the received entry was lost
            }
            const auto it = awaiting_.find(id);
            if (it != awaiting_.end()) {
                awaiting_by_deadline_.erase({ it->second, id });
                awaiting_.erase(it);
                a.events.push_back({ .kind = event_kind::delivered, .id = id });
            } else {
                a.ignored_entries++;
            }
        } else {
            a.ignored_entries++;
        }
    }
    return a;
}

sender_window::actions sender_window::refuse(std::span<const uint64_t> ids, time_point now)
{
    actions a;
    for (const uint64_t id : ids) {
        const auto it = pending_.find(id);
        if (it == pending_.end()) {
            a.ignored_entries++;
            continue;
        }
        erase_deadlines(id, it->second);
        a.events.push_back(ended(event_kind::refused_by_peer, id, it->second));
        if (obs_ != nullptr) {
            end_tracking(it->second, false, now);
        }
        pending_.erase(it);
    }
    return a;
}

sender_window::actions sender_window::poll(time_point now)
{
    actions a;
    while (!by_deadline_.empty() && by_deadline_.begin()->first <= now) {
        const msg_id id = by_deadline_.begin()->second;
        by_deadline_.erase(by_deadline_.begin());
        const auto it = pending_.find(id);
        entry& e = it->second;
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
        by_deadline_.insert({ e.deadline, id });
        a.retransmit.push_back({ .id = id, .payload = e.payload, .attempt = e.attempts });
    }
    while (!awaiting_by_deadline_.empty() && awaiting_by_deadline_.begin()->first <= now) {
        const msg_id id = awaiting_by_deadline_.begin()->second;
        awaiting_by_deadline_.erase(awaiting_by_deadline_.begin());
        awaiting_.erase(id);
        a.events.push_back({ .kind = event_kind::delivery_timeout, .id = id });
    }
    return a;
}

uint64_t sender_window::watermark()
{
    const uint64_t w = pending_.empty() ? last_sent_ : pending_.begin()->first - 1;
    if (w < watermark_) {
        anomalies_++;
        return watermark_;
    }
    watermark_ = w;
    return w;
}

time_point sender_window::next_deadline() const
{
    time_point t = time_point::max();
    if (!by_deadline_.empty()) {
        t = by_deadline_.begin()->first;
    }
    if (!block_deadlines_.empty()) {
        t = std::min(t, std::get<0>(*block_deadlines_.begin()));
    }
    if (!awaiting_by_deadline_.empty()) {
        t = std::min(t, awaiting_by_deadline_.begin()->first);
    }
    return t;
}

} // namespace mdp
