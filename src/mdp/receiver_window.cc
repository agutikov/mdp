#include "receiver_window.h"

#include "blocks.h"
#include "mdp/config.h"
#include "memory.h"
#include "payload_copy.h"
#include "sender_window.h"
#include "wire.h"

#include <algorithm>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <map>
#include <memory>
#include <new>
#include <utility>
#include <vector>

namespace mdp {

namespace {

// The budget of a window that is given none: the keys max_reassembly_bytes and max_incomplete_messages at their
// defaults, for messages of the window's sizes.
std::shared_ptr<reassembly_budget> private_budget(const receiver_window::params& p)
{
    config c;
    c.block_size = p.block_size;
    c.max_message_size = p.max_message_size;
    return std::make_shared<reassembly_budget>(c.reassembly_limit(), c.max_incomplete_messages);
}

} // namespace

receiver_window::receiver_window(params p) :
    params_(std::move(p)),
    own_blocks_(params_.memory.blocks != nullptr ? nullptr : std::make_unique<heap_blocks>(params_.block_size)),
    blocks_(params_.memory.blocks != nullptr ? params_.memory.blocks : own_blocks_.get()),
    placed_(params_.placed_bytes != nullptr ? params_.placed_bytes : &placed_local_), budget_(params_.budget),
    ring_(params_.memory.nodes), far_(params_.memory.nodes), refused_(params_.memory.nodes),
    refused_by_due_(params_.memory.nodes), rasm_(params_.memory.nodes), expiry_(params_.memory.nodes),
    report_due_(params_.memory.nodes)
{
    if (!budget_) {
        budget_ = private_budget(params_);
    }
    if (params_.memory.eager) {
        grow(std::bit_ceil(std::max<size_t>(params_.id_span, first_ring)));
    }
}

receiver_window::~receiver_window()
{
    while (!rasm_.empty()) {
        drop(rasm_.begin());
    }
}

receiver_window::record* receiver_window::find(msg_id id)
{
    if (!ring_.empty()) {
        record& r = ring_[id & (ring_.size() - 1)];
        if (r.id == id) {
            return &r;
        }
    }
    if (far_.empty()) {
        return nullptr;
    }
    const auto it = far_.find(id);
    return it == far_.end() ? nullptr : &it->second;
}

const receiver_window::record* receiver_window::find(msg_id id) const
{
    if (!ring_.empty()) {
        const record& r = ring_[id & (ring_.size() - 1)];
        if (r.id == id) {
            return &r;
        }
    }
    if (far_.empty()) {
        return nullptr;
    }
    const auto it = far_.find(id);
    return it == far_.end() ? nullptr : &it->second;
}

receiver_window::verdict receiver_window::classify(msg_id id) const
{
    if (id <= pccmid_) {
        return verdict::stale;
    }
    if (beyond(id)) {
        return verdict::beyond;
    }
    return find(id) != nullptr ? verdict::duplicate : verdict::fresh;
}

// A new record for `id`, above the watermark and not there yet; in the ring when it is within the ring's span (which
// grows to the one the window may have), else apart.
receiver_window::record& receiver_window::create(msg_id id)
{
    const size_t span = id - pccmid_;
    const size_t most = std::bit_ceil(std::max<size_t>(params_.id_span, first_ring));
    if (span > ring_.size() && ring_.size() < most) {
        grow(std::min(std::bit_ceil(std::max(span, first_ring)), most));
    }
    confirmed_count_++;
    record fresh;
    fresh.id = id;
    if (span <= ring_.size()) {
        return ring_[id & (ring_.size() - 1)] = fresh;
    }
    return far_.emplace(id, fresh).first->second;
}

void receiver_window::grow(size_t size)
{
    std::pmr::vector<record> bigger(size, ring_.get_allocator());
    for (const record& r : ring_) {
        if (r.id != 0) {
            bigger[r.id & (size - 1)] = r;
        }
    }
    ring_.swap(bigger);
}

// Puts the record in list `l` after the last one that is not due later than it (the lists are in the order of (due, id);
// a record that is later than the end is almost always the last, so this is a step or two).
void receiver_window::link(size_t l, record& r)
{
    list& q = due_lists_[l];
    r.list = static_cast<uint32_t>(l);
    record* after = q.tail != 0 ? find(q.tail) : nullptr;
    while (after != nullptr && std::pair(after->due, after->id) > std::pair(r.due, r.id)) {
        after = after->prev != 0 ? find(after->prev) : nullptr;
    }
    r.prev = after != nullptr ? after->id : 0;
    r.next = after != nullptr ? after->next : q.head;
    (after != nullptr ? after->next : q.head) = r.id;
    if (r.next != 0) {
        find(r.next)->prev = r.id;
    } else {
        q.tail = r.id;
    }
    nonempty_ |= 1U << l;
}

void receiver_window::unlink(record& r)
{
    if (r.list == no_list) {
        return;
    }
    list& q = due_lists_[r.list];
    (r.prev != 0 ? find(r.prev)->next : q.head) = r.next;
    (r.next != 0 ? find(r.next)->prev : q.tail) = r.prev;
    if (q.head == 0) {
        nonempty_ &= ~(1U << r.list);
    }
    r.list = no_list;
    r.prev = r.next = 0;
}

// The record leaves the window: out of its list, its slot free.
void receiver_window::erase(record& r)
{
    unlink(r);
    confirmed_count_--;
    if (&r >= ring_.data() && &r < ring_.data() + ring_.size()) {
        r = record{};
    } else {
        far_.erase(r.id);
    }
}

size_t receiver_window::list_of(uint32_t sends, uint32_t doublings)
{
    return 1 + std::min<size_t>({ sends, doublings, lists - 2 });
}

void receiver_window::set_due(msg_id id, time_point due)
{
    record* r = find(id);
    if (r == nullptr) {
        r = &create(id);
    } else {
        unlink(*r);
    }
    r->due = due;
    link(0, *r);
}

void receiver_window::accept(msg_id id, time_point now)
{
    if (id <= pccmid_ || find(id) != nullptr) {
        return;
    }
    unsent_++;
    set_due(id, now);
}

void receiver_window::rearm(msg_id id, time_point now)
{
    if (find(id) != nullptr) {
        set_due(id, now);
    }
}

void receiver_window::drop(std::pmr::map<msg_id, reassembly>::iterator it)
{
    const reassembly& r = it->second;
    expiry_.erase({ r.last_progress + params_.reassembly_timeout, it->first });
    if (r.dirty) {
        report_due_.erase({ r.report_due, it->first });
    }
    if (r.table != nullptr) { // not taken by the application: the blocks go back
        blocks_->give(r.table, r.count, 0);
        params_.memory.large->deallocate(static_cast<void*>(r.table), r.count * sizeof(std::byte*), alignof(std::byte*));
    }
    budget_->release(r.cost);
    rasm_bytes_ -= r.cost;
    rasm_.erase(it);
}

void receiver_window::touch(msg_id id, reassembly& r, time_point now)
{
    expiry_.erase({ r.last_progress + params_.reassembly_timeout, id });
    r.last_progress = now;
    expiry_.insert({ now + params_.reassembly_timeout, id });
}

void receiver_window::mark_dirty(msg_id id, reassembly& r, time_point now)
{
    if (r.dirty) {
        return;
    }
    r.dirty = true;
    r.report_due = std::max(now, r.next_report);
    report_due_.insert({ r.report_due, id });
}

bool receiver_window::refuse(msg_id id, time_point now, size_t max_refused)
{
    auto it = refused_.find(id);
    if (it == refused_.end()) {
        if (refused_.size() >= max_refused) {
            return false;
        }
        it = refused_.emplace(id, rec{}).first;
    } else {
        refused_by_due_.erase({ it->second.due, id });
    }
    it->second.due = now;
    refused_by_due_.insert({ now, id });
    return true;
}

void receiver_window::poll_refused(time_point now, size_t max_ids, std::vector<msg_id>& out)
{
    out.clear();
    while (!refused_by_due_.empty() && refused_by_due_.begin()->first <= now && out.size() < max_ids) {
        const msg_id id = refused_by_due_.begin()->second;
        refused_by_due_.erase(refused_by_due_.begin());
        rec& r = refused_[id];
        r.sends++;
        r.due = now + backoff(params_.delay, r.sends, params_.max_backoff_doublings);
        refused_by_due_.insert({ r.due, id });
        out.push_back(id);
    }
}

// A message we know nothing about: every check precedes the allocation. `accepted`: the reassembly is made and `it` is at it.
receiver_window::block_verdict receiver_window::start_reassembly(const block_in& b,
                                                                 time_point now,
                                                                 std::pmr::map<msg_id, reassembly>::iterator& it)
{
    const uint64_t p = params_.block_size;
    if (b.total > params_.max_message_size || b.total > max_message_size_for(p)) {
        return block_verdict::oversized;
    }
    if (!blocks::is_multipart(b.total, p) || b.block >= blocks::block_count(b.total, p) ||
        b.data.size() != blocks::block_length(b.total, p, b.block)) {
        return block_verdict::mismatch;
    }
    const uint64_t count = blocks::block_count(b.total, p);
    const size_t cost = b.total + wire::window_bytes(count);
    if (!budget_->reserve(cost)) {
        return block_verdict::limit;
    }
    reassembly r;
    r.total = b.total;
    r.count = static_cast<uint32_t>(count);
    // All the blocks of the message, now: the message takes them all or none, as the budget is reserved whole.
    try {
        r.table = static_cast<std::byte**>(params_.memory.large->allocate(count * sizeof(std::byte*), alignof(std::byte*)));
    } catch (const std::bad_alloc&) { // the records' heap has no room: as the budget saying so
        budget_->release(cost);
        return block_verdict::limit;
    }
    try {
        r.bits = buffer(wire::window_bytes(count), *params_.memory.large);
    } catch (const std::bad_alloc&) {
        params_.memory.large->deallocate(static_cast<void*>(r.table), count * sizeof(std::byte*), alignof(std::byte*));
        budget_->release(cost);
        return block_verdict::limit;
    }
    if (!blocks_->take(r.table, count, 0)) { // the blocks of reassembly are all in use: not confirmed, repeated later
        params_.memory.large->deallocate(static_cast<void*>(r.table), count * sizeof(std::byte*), alignof(std::byte*));
        budget_->release(cost);
        return block_verdict::limit;
    }
    std::ranges::fill(r.bits.span(), std::byte{ 0 });
    r.cost = cost;
    r.last_progress = now;
    rasm_bytes_ += cost;
    it = rasm_.emplace(b.id, std::move(r)).first;
    return block_verdict::accepted;
}

receiver_window::block_verdict receiver_window::add_block(const block_in& b,
                                                          time_point now,
                                                          const deliver_fn& deliver,
                                                          bool accept_new)
{
    if (b.id <= pccmid_) {
        return block_verdict::stale;
    }
    if (find(b.id) != nullptr) {
        rearm(b.id, now);
        return block_verdict::duplicate_message;
    }
    if (beyond(b.id)) {
        return block_verdict::beyond;
    }
    const uint64_t p = params_.block_size;
    auto it = rasm_.find(b.id);
    if (it == rasm_.end() && !accept_new) {
        return block_verdict::refused;
    }
    if (it == rasm_.end()) {
        const block_verdict started = start_reassembly(b, now, it);
        if (started != block_verdict::accepted) {
            return started;
        }
    }
    reassembly& r = it->second;
    if (r.total != b.total || b.block >= r.count || b.data.size() != blocks::block_length(r.total, p, b.block)) {
        return block_verdict::mismatch;
    }
    if (blocks::bit_get(r.bits.cspan(), b.block)) {
        mark_dirty(b.id, r, now);
        return block_verdict::duplicate_block;
    }
    copy_payload(*placed_, b.data, r.table[b.block]);
    blocks::bit_set(r.bits.span(), b.block);
    r.have++;
    if (r.have == r.count) {
        block_table complete{ .blocks = r.table, .count = r.count, .total = r.total };
        if (!deliver(complete)) {
            blocks::bit_clear(r.bits.span(), b.block);
            r.have--;
            return block_verdict::queue_full;
        }
        if (complete.blocks == nullptr) { // taken
            r.table = nullptr;
        }
        drop(it);
        accept(b.id, now);
        return block_verdict::completed;
    }
    touch(b.id, r, now);
    mark_dirty(b.id, r, now);
    if (++r.unreported >= params_.report_blocks && params_.report_blocks != 0 && r.report_due > now) {
        // Enough is new that the sender should hear of it now: its places in flight are waiting.
        report_due_.erase({ r.report_due, b.id });
        r.report_due = now;
        report_due_.insert({ r.report_due, b.id });
    }
    return block_verdict::accepted;
}

void receiver_window::reset()
{
    while (!rasm_.empty()) {
        drop(rasm_.begin());
    }
    pccmid_ = 0;
    ring_.assign(ring_.size(), record{});
    far_.clear();
    due_lists_ = {};
    nonempty_ = 0;
    confirmed_count_ = 0;
    refused_.clear();
    refused_by_due_.clear();
    unsent_ = 0;
}

size_t receiver_window::expire(time_point now)
{
    size_t n = 0;
    while (!expiry_.empty() && expiry_.begin()->first <= now) {
        drop(rasm_.find(expiry_.begin()->second));
        n++;
    }
    return n;
}

void receiver_window::on_watermark(uint64_t w)
{
    if (w <= pccmid_) {
        return;
    }
    const uint64_t old = pccmid_;
    pccmid_ = w;
    while (!rasm_.empty() && rasm_.begin()->first <= w) {
        drop(rasm_.begin());
    }
    while (!refused_.empty() && refused_.begin()->first <= w) {
        const auto it = refused_.begin();
        refused_by_due_.erase({ it->second.due, it->first });
        refused_.erase(it);
    }
    // The ids that pccmid has passed leave: the slots of the ring from the old watermark, then the records apart.
    const uint64_t last = w - old;
    for (uint64_t i = 1; confirmed_count_ != 0 && i <= std::min<uint64_t>(last, ring_.size()); i++) {
        record& r = ring_[(old + i) & (ring_.size() - 1)];
        if (r.id == old + i) {
            if (r.sends == 0) {
                unsent_--;
            }
            erase(r);
        }
    }
    while (!far_.empty() && far_.begin()->first <= w) {
        if (far_.begin()->second.sends == 0) {
            unsent_--;
        }
        erase(far_.begin()->second);
    }
}

void receiver_window::poll(time_point now, size_t max_words, bool words, std::vector<entry_out>& out)
{
    out.clear();
    // Collect first: sending reschedules the entries. The next entry due is the earliest of the fronts of the lists.
    while (words && out.size() < max_words && nonempty_ != 0) {
        const record* best = nullptr;
        for (uint32_t bits = nonempty_; bits != 0; bits &= bits - 1) {
            const record* h = find(due_lists_[static_cast<size_t>(std::countr_zero(bits))].head);
            if (h->due <= now && (best == nullptr || std::pair(h->due, h->id) < std::pair(best->due, best->id))) {
                best = h;
            }
        }
        if (best == nullptr) {
            break;
        }
        record& r = *find(best->id);
        unlink(r);
        if (r.sends == 0) {
            unsent_--;
        }
        out.push_back({ .word = wire::make_entry(wire::entry_received, r.id), .repeat = r.sends > 0, .bits = {} });
        // Out of its list until all are collected: an entry whose wait is none is not collected again by this call.
    }
    for (const entry_out& e : out) {
        record& r = *find(wire::entry_id(e.word));
        r.sends++;
        r.due = now + backoff(params_.repeat_delay, r.sends, params_.max_backoff_doublings);
        link(list_of(r.sends, params_.max_backoff_doublings), r);
    }
    // Progress reports of incomplete messages: the whole bitmap of the blocks present,
    // while one fits.
    size_t words_left = max_words > out.size() ? max_words - out.size() : 0;
    while (!report_due_.empty() && report_due_.begin()->first <= now) {
        const msg_id id = report_due_.begin()->second;
        reassembly& r = rasm_.find(id)->second;
        if (1 + (r.bits.size() / wire::word_bytes) > words_left) {
            break;
        }
        const entry_out e{ .word = wire::make_entry(wire::entry_blocks, id), .repeat = false, .bits = r.bits.cspan() };
        words_left -= e.words();
        out.push_back(e);
        report_due_.erase(report_due_.begin());
        r.dirty = false;
        r.next_report = now + params_.delay;
        r.unreported = 0;
    }
}

} // namespace mdp
