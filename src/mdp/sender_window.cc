#include "sender_window.h"

#include "blocks.h"
#include "mdp/config.h"
#include "memory.h"
#include "pending_store.h"
#include "wire.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <memory_resource>
#include <new>
#include <span>
#include <utility>

namespace mdp {

template<class Store>
basic_sender_window<Store>::event basic_sender_window<Store>::ended(event_kind kind, msg_id id, const entry& e)
{
    return {
        .kind = kind,
        .id = id,
        .queued_at = e.queued_at,
        .first_tx = e.first_tx,
        .size = e.bytes.size(),
        .retries = e.blocks ? e.blocks->retries : e.attempts + (e.early ? 1U : 0U),
        .batch = e.batch,
        .lent = e.owner ? nullptr : e.bytes.data(),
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
            obs_->block_retries(e.blocks->attempts[b] + (e.blocks->early[b] ? 1U : 0U));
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
bool basic_sender_window<Store>::begin(msg_id id, time_point queued_at, entry& e)
{
    if (id <= last_sent_) {
        anomalies_++;
        return false;
    }
    last_sent_ = id;
    e.queued_at = queued_at;
    return true;
}

template<class Store>
void basic_sender_window<Store>::add_single(msg_id id, entry&& e, time_point now)
{
    // `now` is the start of the sender round; a message queued during the round has not waited for it.
    e.first_tx = std::max(now, e.queued_at);
    e.deadline = now + params_.retransmission_timeout;
    pending_.add(id, std::move(e));
    pending_.arm(id, *pending_.find(id));
}

template<class Store>
void basic_sender_window<Store>::on_lent(msg_id id,
                                         std::span<const std::byte> bytes,
                                         time_point now,
                                         time_point queued_at,
                                         bool batch)
{
    entry e;
    if (!begin(id, queued_at, e)) {
        return;
    }
    e.bytes = bytes;
    e.batch = batch;
    add_single(id, std::move(e), now);
}

block_state_ptr make_block_state(size_t message_size, size_t block_size, std::pmr::memory_resource* from)
{
    void* const place = from->allocate(sizeof(sender_block_state), alignof(sender_block_state));
    block_state_ptr b;
    try {
        // NOLINTNEXTLINE(cppcoreguidelines-owning-memory): placed in the resource's bytes, given back by the deleter
        b.reset(new (place) sender_block_state(from));
    } catch (...) {
        from->deallocate(place, sizeof(sender_block_state), alignof(sender_block_state));
        throw;
    }
    b->count = static_cast<uint32_t>(blocks::block_count(message_size, block_size));
    b->bits = buffer(wire::window_bytes(b->count), *from);
    std::ranges::fill(b->bits.span(), std::byte{ 0 });
    b->attempts.assign(b->count, 0);
    b->early.assign(b->count, false);
    b->deadline.assign(b->count, time_point{});
    return b;
}

template<class Store>
void basic_sender_window<Store>::on_sent(msg_id id,
                                         payload_ptr payload,
                                         time_point now,
                                         time_point queued_at,
                                         block_state_ptr prepared,
                                         bool batch)
{
    entry e;
    if (!begin(id, queued_at, e)) {
        return;
    }
    e.batch = batch;
    e.bytes = payload->cspan();
    e.owner = std::move(payload);
    if (!is_multipart(e.bytes.size())) {
        add_single(id, std::move(e), now);
        return;
    }
    add_multipart(id, std::move(e), std::move(prepared));
}

template<class Store>
[[gnu::noinline]] void basic_sender_window<Store>::add_multipart(msg_id id, entry&& e, block_state_ptr prepared)
{
    e.blocks = prepared ? std::move(prepared) : make_block_state(e.bytes.size(), params_.block_size, params_.memory.large);
    emit_queue_.push_back(id);
    multipart_pending_++;
    pending_.add(id, std::move(e));
}

template<class Store>
std::span<const std::byte> basic_sender_window<Store>::lent(msg_id id) const
{
    const entry* const e = pending_.find(id);
    return e == nullptr || e->owner ? std::span<const std::byte>{} : e->bytes;
}

template<class Store>
void basic_sender_window<Store>::erase_deadlines(msg_id id, const entry& e)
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
    const entry& e = *pending_.find(id);
    erase_deadlines(id, e);
    a.events.push_back(ended(event_kind::timeout, id, e));
    if (obs_ != nullptr) {
        end_tracking(e, false, now);
    }
    multipart_pending_ -= e.blocks ? 1U : 0U;
    pending_.erase(id);
}

template<class Store>
void basic_sender_window<Store>::abandon_all(time_point now, event_kind pending_kind, actions& a)
{
    pending_.for_each([&](msg_id id, const entry& e) {
        a.events.push_back(ended(pending_kind, id, e));
        if (obs_ != nullptr) {
            end_tracking(e, false, now);
        }
    });
    pending_.clear();
    block_deadlines_.clear();
    emit_queue_.clear();
    multipart_pending_ = 0;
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
bool basic_sender_window<Store>::take_early(const transmission& t, time_point now)
{
    entry* const e = pending_.find(t.id);
    if (t.multipart) {
        if (!block_wanted(t.id, t.block)) {
            return false;
        }
        e->blocks->early[t.block] = true;
        e->blocks->retries++;
    } else {
        if (e == nullptr || e->blocks) {
            return false;
        }
        e->early = true;
    }
    if (obs_ != nullptr) {
        note_retransmission(*e, t.previous, true, now);
    }
    return true;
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
void basic_sender_window<Store>::on_block_entry(msg_id id, std::span<const std::byte> bits, time_point now, actions& a)
{
    entry* e = pending_.find(id);
    if (e == nullptr || !e->blocks) {
        a.ignored_entries++;
        return;
    }
    block_state& m = *e->blocks;
    if (bits.size() != wire::window_bytes(m.count)) {
        a.ignored_entries++;
        return;
    }
    for (uint32_t b = 0; b < m.count; b++) {
        // A report repeats everything the peer has: a byte of it with nothing new is passed at once.
        if (b % wire::bits_per_byte == 0 &&
            (bits[b / wire::bits_per_byte] & ~m.bits.cspan()[b / wire::bits_per_byte]) == std::byte{ 0 }) {
            b += wire::bits_per_byte - 1;
            continue;
        }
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
        m.highest = std::max(m.highest, b);
    }
    if (m.confirmed == m.count) {
        settle(id, now, a);
    } else {
        send_blocks_early(id, *e, a);
    }
}

template<class Store>
void basic_sender_window<Store>::send_blocks_early(msg_id id, entry& e, actions& a)
{
    block_state& m = *e.blocks;
    if (params_.early_distance == 0 || m.highest < params_.early_distance) {
        return;
    }
    const uint64_t last = m.highest - params_.early_distance; // blocks up to it are far enough below
    for (; m.early_next <= last; m.early_next++) {
        const uint32_t b = m.early_next;
        if (blocks::bit_get(m.bits.cspan(), b) || m.attempts[b] != 0) {
            continue;
        }
        a.retransmit.push_back({
            .id = id,
            .payload = e.owner,
            .attempt = 0,
            .block = b,
            .multipart = true,
            .early = true,
            .previous = m.deadline[b] - params_.retransmission_timeout,
        });
    }
}

template<class Store>
void basic_sender_window<Store>::send_singles_early(actions& a)
{
    if (params_.early_distance == 0 || max_confirmed_ < params_.early_distance || pending_.size() == 0) {
        return;
    }
    const msg_id last = max_confirmed_ - params_.early_distance; // ids up to it are far enough below
    for (early_next_ = std::max(early_next_, pending_.oldest()); early_next_ <= last; early_next_++) {
        const entry* e = pending_.find(early_next_);
        // A message of many blocks is repaired by its own reports; one the timer sent again has had its copy.
        if (e == nullptr || e->blocks || e->attempts != 0) {
            continue;
        }
        a.retransmit.push_back({ .id = early_next_, .payload = e->owner, .early = true, .previous = e->first_tx });
    }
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
void basic_sender_window<Store>::take(time_point now, size_t max, size_t max_new, actions& a)
{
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
        a.retransmit.push_back({ .id = id, .payload = e.owner, .attempt = m.attempts[b], .block = b, .multipart = true });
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
        a.retransmit.push_back({ .id = id, .payload = e.owner, .attempt = 0, .block = b, .multipart = true });
        budget--;
    }
}

template<class Store>
void basic_sender_window<Store>::settle(msg_id id, time_point now, actions& a)
{
    const entry& e = *pending_.find(id);
    erase_deadlines(id, e);
    a.events.push_back(ended(event_kind::delivered, id, e));
    if (obs_ != nullptr) {
        end_tracking(e, true, now);
    }
    multipart_pending_ -= e.blocks ? 1U : 0U;
    pending_.erase(id);
}

template<class Store>
void basic_sender_window<Store>::on_entries(std::span<const uint64_t> entries, time_point now, actions& a)
{
    for (const uint64_t word : entries) {
        const msg_id id = wire::entry_id(word);
        if (wire::entry_type(word) == wire::entry_received && pending_.find(id) != nullptr) {
            max_confirmed_ = std::max(max_confirmed_, id);
            settle(id, now, a);
        } else {
            a.ignored_entries++;
        }
    }
    // Once the whole datagram is taken: what it confirms is not missing.
    send_singles_early(a);
}

template<class Store>
void basic_sender_window<Store>::refuse(std::span<const uint64_t> ids, time_point now, actions& a)
{
    for (const uint64_t id : ids) {
        const entry* e = pending_.find(id);
        if (e == nullptr) {
            a.ignored_entries++;
            continue;
        }
        erase_deadlines(id, *e);
        a.events.push_back(ended(event_kind::refused_by_peer, id, *e));
        if (obs_ != nullptr) {
            end_tracking(*e, false, now);
        }
        multipart_pending_ -= e->blocks ? 1U : 0U;
        pending_.erase(id);
    }
}

template<class Store>
void basic_sender_window<Store>::poll(time_point now, actions& a)
{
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
        a.retransmit.push_back({ .id = id, .payload = e.owner, .attempt = e.attempts });
    }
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
