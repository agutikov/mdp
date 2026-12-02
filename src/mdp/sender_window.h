#pragma once

// sender_window: the reliable-delivery state of the data one instance sends to
// one peer. A pure state machine: no sockets, no threads, no clock; the time is
// an argument and what has to happen is returned.
//
//   pending            transmitted, no received-confirmation yet (retransmitted)
//   awaiting_delivery  received-confirmed, no delivered-confirmation yet
//
// The watermark announced to the peer is (smallest pending id) - 1, or the last
// transmitted id when nothing is pending; it never decreases.

#include "mdp/buffer.h"
#include "mdp/messages.h"
#include "wire.h"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <map>
#include <memory>
#include <set>
#include <span>
#include <vector>

namespace mdp {

using time_point = std::chrono::steady_clock::time_point;

// Wait after the k-th transmission of a message (or after the k-th send of an
// entry): base * 2^min(k, backoff_cap_exponent).
constexpr unsigned backoff_cap_exponent = 6;

inline std::chrono::milliseconds backoff(std::chrono::milliseconds base, uint32_t k)
{
    return base * (1u << std::min<uint32_t>(k, backoff_cap_exponent));
}

class sender_window
{
public:
    using payload_ptr = std::shared_ptr<const buffer>;

    struct params
    {
        std::chrono::milliseconds retransmission_timeout{ 200 };
        uint32_t max_retries = 10;
        std::chrono::milliseconds delivery_timeout{ 60'000 };
    };

    struct transmission
    {
        msg_id id;
        payload_ptr payload;
        uint32_t attempt; // 0 is never returned; 1 is the first retransmission
    };

    enum class event_kind
    {
        received,         // received-confirmed
        delivered,        // delivered-confirmed
        timeout,          // abandoned after the retry limit (outcome unknown)
        delivery_timeout, // received, but no delivered-confirmation in time
    };

    struct event
    {
        event_kind kind;
        msg_id id;
    };

    struct actions
    {
        std::vector<transmission> retransmit;
        std::vector<event> events;
        uint32_t ignored_entries = 0; // entries for ids that are not waiting
    };

    explicit sender_window(params p) : params_(p) {}

    // The first transmission of `id` (ids are strictly increasing) happens now.
    void on_sent(msg_id id, payload_ptr payload, time_point now);

    // Entry words of a confirmation (wire::make_entry).
    actions on_entries(std::span<const uint64_t> entries, time_point now);

    // Retransmissions that are due and messages to abandon.
    actions poll(time_point now);

    // The watermark to announce. Non-decreasing: when the computed value would
    // decrease (which means the window was misused) the earlier value is kept
    // and the anomaly counted.
    uint64_t watermark();

    size_t pending() const { return pending_.size(); }
    size_t awaiting_delivery() const { return awaiting_.size(); }
    bool empty() const { return pending_.empty() && awaiting_.empty(); }
    uint64_t last_sent() const { return last_sent_; }
    uint64_t anomalies() const { return anomalies_; }

    // The earliest time at which poll() has something to do; time_point::max() if none.
    time_point next_deadline() const;

private:
    struct entry
    {
        payload_ptr payload;
        uint32_t attempts = 0;
        time_point deadline;
    };

    params params_;
    std::map<msg_id, entry> pending_;
    std::set<std::pair<time_point, msg_id>> by_deadline_;
    std::map<msg_id, time_point> awaiting_;
    std::set<std::pair<time_point, msg_id>> awaiting_by_deadline_;
    uint64_t last_sent_ = 0;
    uint64_t watermark_ = 0;
    uint64_t anomalies_ = 0;

    void settle(msg_id id, time_point now, actions& a); // pending -> awaiting_delivery
};

} // namespace mdp
