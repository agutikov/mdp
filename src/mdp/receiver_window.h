#pragma once

// receiver_window: the reliable-delivery state of the data one instance receives
// from one peer. A pure state machine (see sender_window.h): time is an
// argument, the entries to send are returned.
//
//   pccmid        highest watermark the peer announced: ids up to it are settled
//   confirmed     ids accepted and confirmed (received entry) that pccmid has
//                 not passed yet; they also are the duplicate-detection set
//   delivered     delivered entries still being repeated (bounded retries)

#include "mdp/messages.h"
#include "sender_window.h"
#include "wire.h"

#include <chrono>
#include <cstdint>
#include <map>
#include <set>
#include <tuple>
#include <vector>

namespace mdp {

class receiver_window
{
public:
    struct params
    {
        std::chrono::milliseconds delay{ 100 }; // base of the entry back-off
        uint32_t max_retries = 10;              // repeats of a delivered entry
    };

    enum class verdict
    {
        fresh,     // not seen: queue it, then accept()
        duplicate, // seen, its confirmation is pending: drop, rearm()
        stale,     // settled at the sender (id <= pccmid): drop
    };

    struct entry_out
    {
        uint64_t word; // wire::make_entry
        bool repeat;   // not the first send of this entry
    };

    explicit receiver_window(params p) : params_(p) {}

    verdict classify(msg_id id) const;

    // The message `id` (classified fresh) was queued for the application: its
    // received entry is due now.
    void accept(msg_id id, time_point now);

    // A duplicate arrived: its received entry is due now.
    void rearm(msg_id id, time_point now);

    // The peer announced a watermark; older announcements (reordering) are ignored.
    void on_watermark(uint64_t w);

    // The application took message `id`: its delivered entry is due now.
    void on_delivered(msg_id id, time_point now);

    // Up to `max` entries that are due, each returned once per call; schedules
    // their next send.
    std::vector<entry_out> poll(time_point now, size_t max);

    uint64_t pccmid() const { return pccmid_; }
    size_t confirmed() const { return confirmed_.size(); }
    size_t delivered() const { return delivered_.size(); }
    // Entries not yet sent for the first time.
    size_t unsent() const { return unsent_; }
    bool empty() const { return confirmed_.empty() && delivered_.empty(); }
    time_point next_due() const;

private:
    struct rec
    {
        uint32_t sends = 0;
        time_point due;
    };
    // (due, type, id)
    using key = std::tuple<time_point, uint8_t, msg_id>;

    params params_;
    uint64_t pccmid_ = 0;
    std::map<msg_id, rec> confirmed_;
    std::map<msg_id, rec> delivered_;
    std::set<key> by_due_;
    size_t unsent_ = 0;

    void set_due(std::map<msg_id, rec>& m, uint8_t type, msg_id id, time_point due);
};

} // namespace mdp
