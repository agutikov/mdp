// The reference of the confirmed ids and their due times of receiver_window: a std::map of the ids and a std::set of
// (due, id), the form the window had before its records were a ring and its due ids lists. Only what the differential
// test of receiver_window feeds it (no reassembly, no refused ids); the behaviour is the window's, line by line.
#pragma once

#include "receiver_window.h"

#include <map>
#include <set>
#include <vector>

namespace mdp::reference {

class receiver_window
{
public:
    using entry_out = mdp::receiver_window::entry_out;
    using verdict = mdp::receiver_window::verdict;

    explicit receiver_window(const mdp::receiver_window::params& p) : params_(p) {}

    [[nodiscard]] verdict classify(msg_id id) const
    {
        if (id <= pccmid_) {
            return verdict::stale;
        }
        return confirmed_.contains(id) ? verdict::duplicate : verdict::fresh;
    }
    void accept(msg_id id, time_point now)
    {
        if (confirmed_.contains(id) || id <= pccmid_) {
            return;
        }
        unsent_++;
        set_due(id, now);
    }
    void rearm(msg_id id, time_point now)
    {
        if (confirmed_.contains(id)) {
            set_due(id, now);
        }
    }
    void on_watermark(uint64_t w)
    {
        if (w <= pccmid_) {
            return;
        }
        pccmid_ = w;
        while (!confirmed_.empty() && confirmed_.begin()->first <= w) {
            const auto it = confirmed_.begin();
            by_due_.erase({ it->second.due, it->first });
            if (it->second.sends == 0) {
                unsent_--;
            }
            confirmed_.erase(it);
        }
    }
    void reset()
    {
        pccmid_ = 0;
        confirmed_.clear();
        by_due_.clear();
        unsent_ = 0;
    }
    std::vector<entry_out> poll(time_point now, size_t max_words)
    {
        std::vector<entry_out> out;
        std::vector<key> due;
        for (auto it = by_due_.begin(); it != by_due_.end() && it->first <= now && due.size() < max_words; ++it) {
            due.push_back(*it);
        }
        for (const key& k : due) {
            const msg_id id = k.second;
            rec& r = confirmed_[id];
            by_due_.erase(k);
            if (r.sends == 0) {
                unsent_--;
            }
            out.push_back({ .word = wire::make_entry(wire::entry_received, id), .repeat = r.sends > 0, .bits = {} });
            r.sends++;
            r.due = now + backoff(params_.repeat_delay, r.sends, params_.max_backoff_doublings);
            by_due_.insert({ r.due, id });
        }
        return out;
    }
    [[nodiscard]] uint64_t pccmid() const { return pccmid_; }
    [[nodiscard]] size_t confirmed() const { return confirmed_.size(); }
    [[nodiscard]] size_t unsent() const { return unsent_; }

private:
    struct rec
    {
        uint32_t sends = 0;
        time_point due;
    };
    using key = std::pair<time_point, msg_id>;

    void set_due(msg_id id, time_point due)
    {
        rec& r = confirmed_[id];
        by_due_.erase({ r.due, id });
        r.due = due;
        by_due_.insert({ due, id });
    }

    mdp::receiver_window::params params_;
    uint64_t pccmid_ = 0;
    std::map<msg_id, rec> confirmed_;
    std::set<key> by_due_;
    size_t unsent_ = 0;
};

} // namespace mdp::reference
