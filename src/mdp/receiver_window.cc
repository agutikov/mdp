#include "receiver_window.h"

#include "blocks.h"

#include <cstring>

namespace mdp {

receiver_window::receiver_window(params p) : params_(std::move(p)), budget_(params_.budget)
{
    if (!budget_) {
        budget_ = std::make_shared<reassembly_budget>(size_t{ 64 } << 20, 1024);
    }
}

receiver_window::~receiver_window()
{
    while (!rasm_.empty()) {
        drop(rasm_.begin());
    }
}

receiver_window::verdict receiver_window::classify(msg_id id) const
{
    if (id <= pccmid_) {
        return verdict::stale;
    }
    return confirmed_.count(id) ? verdict::duplicate : verdict::fresh;
}

void receiver_window::set_due(std::map<msg_id, rec>& m, uint8_t type, msg_id id, time_point due)
{
    rec& r = m[id];
    by_due_.erase({ r.due, type, id });
    r.due = due;
    by_due_.insert({ due, type, id });
}

void receiver_window::accept(msg_id id, time_point now)
{
    if (confirmed_.count(id) || id <= pccmid_) {
        return;
    }
    unsent_++;
    set_due(confirmed_, wire::entry_received, id, now);
}

void receiver_window::rearm(msg_id id, time_point now)
{
    if (confirmed_.count(id)) {
        set_due(confirmed_, wire::entry_received, id, now);
    }
}

void receiver_window::drop(std::map<msg_id, reassembly>::iterator it)
{
    reassembly& r = it->second;
    expiry_.erase({ r.last_progress + params_.reassembly_timeout, it->first });
    if (r.dirty) {
        report_due_.erase({ r.report_due, it->first });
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

std::vector<msg_id> receiver_window::poll_refused(time_point now, size_t max_ids)
{
    std::vector<msg_id> out;
    while (!refused_by_due_.empty() && refused_by_due_.begin()->first <= now && out.size() < max_ids) {
        const msg_id id = refused_by_due_.begin()->second;
        refused_by_due_.erase(refused_by_due_.begin());
        rec& r = refused_[id];
        r.sends++;
        r.due = now + backoff(params_.delay, r.sends);
        refused_by_due_.insert({ r.due, id });
        out.push_back(id);
    }
    return out;
}

receiver_window::block_verdict receiver_window::add_block(const block_in& b,
                                                          time_point now,
                                                          const deliver_fn& deliver,
                                                          bool accept_new)
{
    if (b.id <= pccmid_) {
        return block_verdict::stale;
    }
    if (confirmed_.count(b.id)) {
        rearm(b.id, now);
        return block_verdict::duplicate_message;
    }
    const uint64_t p = params_.block_size;
    auto it = rasm_.find(b.id);
    if (it == rasm_.end() && !accept_new) {
        return block_verdict::refused;
    }
    if (it == rasm_.end()) {
        // A message we know nothing about: every check precedes the allocation.
        if (b.total > params_.max_message_size || b.total > max_message_size_for(p)) {
            return block_verdict::oversized;
        }
        if (!blocks::is_multipart(b.total, p) || b.block >= blocks::block_count(b.total, p) ||
            b.data.size() != blocks::block_length(b.total, p, b.block)) {
            return block_verdict::mismatch;
        }
        uint64_t count = blocks::block_count(b.total, p);
        size_t cost = b.total + wire::window_bytes(count);
        if (!budget_->reserve(cost)) {
            return block_verdict::limit;
        }
        reassembly r;
        r.total = b.total;
        r.count = static_cast<uint32_t>(count);
        r.data = buffer(b.total);
        r.bits = buffer(wire::window_bytes(count));
        std::memset(r.bits.data(), 0, r.bits.size());
        r.cost = cost;
        r.last_progress = now;
        rasm_bytes_ += cost;
        it = rasm_.emplace(b.id, std::move(r)).first;
    }
    reassembly& r = it->second;
    if (r.total != b.total || b.block >= r.count || b.data.size() != blocks::block_length(r.total, p, b.block)) {
        return block_verdict::mismatch;
    }
    if (blocks::bit_get(r.bits.cspan(), b.block)) {
        mark_dirty(b.id, r, now);
        return block_verdict::duplicate_block;
    }
    std::memcpy(r.data.data() + blocks::block_offset(b.block, p), b.data.data(), b.data.size());
    blocks::bit_set(r.bits.span(), b.block);
    r.have++;
    if (r.have == r.count) {
        if (!deliver(r.data)) {
            blocks::bit_clear(r.bits.span(), b.block);
            r.have--;
            return block_verdict::queue_full;
        }
        drop(it);
        accept(b.id, now);
        return block_verdict::completed;
    }
    touch(b.id, r, now);
    mark_dirty(b.id, r, now);
    return block_verdict::accepted;
}

void receiver_window::reset()
{
    while (!rasm_.empty()) {
        drop(rasm_.begin());
    }
    pccmid_ = 0;
    confirmed_.clear();
    delivered_.clear();
    refused_.clear();
    refused_by_due_.clear();
    by_due_.clear();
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
    pccmid_ = w;
    while (!rasm_.empty() && rasm_.begin()->first <= w) {
        drop(rasm_.begin());
    }
    while (!refused_.empty() && refused_.begin()->first <= w) {
        auto it = refused_.begin();
        refused_by_due_.erase({ it->second.due, it->first });
        refused_.erase(it);
    }
    while (!confirmed_.empty() && confirmed_.begin()->first <= w) {
        auto it = confirmed_.begin();
        by_due_.erase({ it->second.due, wire::entry_received, it->first });
        if (it->second.sends == 0) {
            unsent_--;
        }
        confirmed_.erase(it);
    }
}

void receiver_window::on_delivered(msg_id id, time_point now)
{
    if (delivered_.count(id)) {
        return;
    }
    unsent_++;
    set_due(delivered_, wire::entry_delivered, id, now);
}

std::vector<receiver_window::entry_out> receiver_window::poll(time_point now, size_t max_words)
{
    const size_t max = max_words;
    std::vector<entry_out> out;
    // Collect first: sending reschedules the entries.
    std::vector<key> due;
    for (auto it = by_due_.begin(); it != by_due_.end() && std::get<0>(*it) <= now && due.size() < max; ++it) {
        due.push_back(*it);
    }
    for (const key& k : due) {
        uint8_t type = std::get<1>(k);
        msg_id id = std::get<2>(k);
        auto& m = type == wire::entry_received ? confirmed_ : delivered_;
        rec& r = m[id];
        by_due_.erase(k);
        if (r.sends == 0) {
            unsent_--;
        }
        out.push_back({ wire::make_entry(type, id), r.sends > 0 });
        r.sends++;
        // sends - 1 repeats are done; max_retries + 1 would wrap for the largest value.
        if (type == wire::entry_delivered && r.sends - 1 >= params_.max_retries) {
            m.erase(id);
            continue;
        }
        r.due = now + backoff(params_.delay, r.sends);
        by_due_.insert({ r.due, type, id });
    }
    // Progress reports of incomplete messages: the whole bitmap of the blocks present,
    // while one fits.
    size_t words_left = max > out.size() ? max - out.size() : 0;
    while (!report_due_.empty() && report_due_.begin()->first <= now) {
        msg_id id = report_due_.begin()->second;
        reassembly& r = rasm_.find(id)->second;
        if (1 + r.bits.size() / 8 > words_left) {
            break;
        }
        auto bits = std::make_shared<buffer>(r.bits.cspan());
        entry_out e{ wire::make_entry(wire::entry_blocks, id), false, std::move(bits) };
        words_left -= e.words();
        out.push_back(std::move(e));
        report_due_.erase(report_due_.begin());
        r.dirty = false;
        r.next_report = now + params_.delay;
    }
    return out;
}

time_point receiver_window::next_due() const
{
    time_point t = by_due_.empty() ? time_point::max() : std::get<0>(*by_due_.begin());
    if (!report_due_.empty()) {
        t = std::min(t, report_due_.begin()->first);
    }
    if (!refused_by_due_.empty()) {
        t = std::min(t, refused_by_due_.begin()->first);
    }
    if (!expiry_.empty()) {
        t = std::min(t, expiry_.begin()->first);
    }
    return t;
}

} // namespace mdp
