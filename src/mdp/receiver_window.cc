#include "receiver_window.h"

namespace mdp {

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

void receiver_window::on_watermark(uint64_t w)
{
    if (w <= pccmid_) {
        return;
    }
    pccmid_ = w;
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

std::vector<receiver_window::entry_out> receiver_window::poll(time_point now, size_t max)
{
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
        if (type == wire::entry_delivered && r.sends >= params_.max_retries + 1) {
            m.erase(id);
            continue;
        }
        r.due = now + backoff(params_.delay, r.sends);
        by_due_.insert({ r.due, type, id });
    }
    return out;
}

time_point receiver_window::next_due() const
{
    return by_due_.empty() ? time_point::max() : std::get<0>(*by_due_.begin());
}

} // namespace mdp
