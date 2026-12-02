#include "sender_window.h"

namespace mdp {

void sender_window::on_sent(msg_id id, payload_ptr payload, time_point now)
{
    if (id <= last_sent_) {
        anomalies_++;
        return;
    }
    last_sent_ = id;
    entry e;
    e.payload = std::move(payload);
    e.deadline = now + params_.retransmission_timeout;
    by_deadline_.insert({ e.deadline, id });
    pending_.emplace(id, std::move(e));
}

void sender_window::settle(msg_id id, time_point now, actions& a)
{
    auto it = pending_.find(id);
    by_deadline_.erase({ it->second.deadline, id });
    pending_.erase(it);
    a.events.push_back({ event_kind::received, id });
    time_point d = now + params_.delivery_timeout;
    awaiting_.emplace(id, d);
    awaiting_by_deadline_.insert({ d, id });
}

sender_window::actions sender_window::on_entries(std::span<const uint64_t> entries, time_point now)
{
    actions a;
    for (uint64_t word : entries) {
        msg_id id = wire::entry_id(word);
        uint8_t type = wire::entry_type(word);
        if (type == wire::entry_received) {
            if (pending_.count(id)) {
                settle(id, now, a);
            } else {
                a.ignored_entries++;
            }
        } else if (type == wire::entry_delivered) {
            if (pending_.count(id)) {
                settle(id, now, a); // the received entry was lost
            }
            auto it = awaiting_.find(id);
            if (it != awaiting_.end()) {
                awaiting_by_deadline_.erase({ it->second, id });
                awaiting_.erase(it);
                a.events.push_back({ event_kind::delivered, id });
            } else {
                a.ignored_entries++;
            }
        } else {
            a.ignored_entries++;
        }
    }
    return a;
}

sender_window::actions sender_window::poll(time_point now)
{
    actions a;
    while (!by_deadline_.empty() && by_deadline_.begin()->first <= now) {
        msg_id id = by_deadline_.begin()->second;
        by_deadline_.erase(by_deadline_.begin());
        auto it = pending_.find(id);
        entry& e = it->second;
        if (e.attempts >= params_.max_retries) {
            pending_.erase(it);
            a.events.push_back({ event_kind::timeout, id });
            continue;
        }
        e.attempts++;
        e.deadline = now + backoff(params_.retransmission_timeout, e.attempts);
        by_deadline_.insert({ e.deadline, id });
        a.retransmit.push_back({ id, e.payload, e.attempts });
    }
    while (!awaiting_by_deadline_.empty() && awaiting_by_deadline_.begin()->first <= now) {
        msg_id id = awaiting_by_deadline_.begin()->second;
        awaiting_by_deadline_.erase(awaiting_by_deadline_.begin());
        awaiting_.erase(id);
        a.events.push_back({ event_kind::delivery_timeout, id });
    }
    return a;
}

uint64_t sender_window::watermark()
{
    uint64_t w = pending_.empty() ? last_sent_ : pending_.begin()->first - 1;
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
    if (!awaiting_by_deadline_.empty()) {
        t = std::min(t, awaiting_by_deadline_.begin()->first);
    }
    return t;
}

} // namespace mdp
