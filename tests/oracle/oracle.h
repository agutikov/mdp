// The oracle: an ideal reliable channel, brute force. It records what the
// application sent and what the receiving application got, and says whether
// the implementation under test behaved like a reliable message channel:
//
//   - every message received by the application was sent, with the same payload
//     (the two events are recorded by different threads, so a message may be
//     recorded as received before the sender has recorded it as sent: it is
//     judged when the send is recorded, or at verify(true), never before)
//   - no message was received by the application twice
//   - once the system has quiesced, every message that was sent and not
//     reported as timed out was received by the application
//
// (A message reported as timed out has an unknown outcome: it may or may not
// have been received.) No protocol knowledge: sets and hashes only.
#pragma once

#include <cstddef>
#include <cstdint>
#include <map>
#include <mutex>
#include <set>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace oracle {

inline uint64_t fnv(std::span<const std::byte> data)
{
    uint64_t h = 1469598103934665603ull;
    for (std::byte b : data) {
        h = (h ^ static_cast<uint8_t>(b)) * 1099511628211ull;
    }
    return h;
}

class reliable_channel
{
public:
    using key = std::pair<uint64_t, uint64_t>; // (peer, message id)

    void sent(uint64_t peer, uint64_t id, std::span<const std::byte> payload)
    {
        std::lock_guard<std::mutex> l(m_);
        if (!sent_.emplace(key{ peer, id }, entry{ fnv(payload), payload.size() }).second) {
            problems_.push_back("oracle: message sent twice with the same id " + name(peer, id));
            return;
        }
        auto early = early_.find({ peer, id });
        if (early != early_.end()) {
            if (early->second.hash != fnv(payload) || early->second.size != payload.size()) {
                problems_.push_back("payload differs from what was sent: " + name(peer, id));
            }
            early_.erase(early);
        }
    }

    void received(uint64_t peer, uint64_t id, std::span<const std::byte> payload)
    {
        std::lock_guard<std::mutex> l(m_);
        auto it = sent_.find({ peer, id });
        if (it == sent_.end()) {
            early_.emplace(key{ peer, id }, entry{ fnv(payload), payload.size() }); // judged when sent() or verify() comes
        } else if (it->second.hash != fnv(payload) || it->second.size != payload.size()) {
            problems_.push_back("payload differs from what was sent: " + name(peer, id));
        }
        if (!received_.insert({ peer, id }).second) {
            problems_.push_back("received twice: " + name(peer, id));
        }
    }

    void timed_out(uint64_t peer, uint64_t id)
    {
        std::lock_guard<std::mutex> l(m_);
        timed_out_.insert({ peer, id });
    }

    // Problems found so far; with `quiesced` also the messages that were lost.
    std::vector<std::string> verify(bool quiesced) const
    {
        std::lock_guard<std::mutex> l(m_);
        std::vector<std::string> p = problems_;
        if (quiesced) {
            for (const auto& e : early_) {
                p.push_back("received a message that was never sent: " + name(e.first.first, e.first.second));
            }
            for (const auto& s : sent_) {
                if (!received_.count(s.first) && !timed_out_.count(s.first)) {
                    p.push_back("lost: " + name(s.first.first, s.first.second));
                }
            }
        }
        return p;
    }

    size_t sent_count() const
    {
        std::lock_guard<std::mutex> l(m_);
        return sent_.size();
    }
    size_t received_count() const
    {
        std::lock_guard<std::mutex> l(m_);
        return received_.size();
    }
    size_t timed_out_count() const
    {
        std::lock_guard<std::mutex> l(m_);
        return timed_out_.size();
    }
    std::set<key> received_set() const
    {
        std::lock_guard<std::mutex> l(m_);
        return received_;
    }

private:
    struct entry
    {
        uint64_t hash;
        size_t size;
    };
    static std::string name(uint64_t peer, uint64_t id) { return "peer " + std::to_string(peer) + " id " + std::to_string(id); }

    mutable std::mutex m_;
    std::map<key, entry> sent_;
    std::set<key> received_;
    std::set<key> timed_out_;
    std::map<key, entry> early_; // received, not (yet) recorded as sent
    std::vector<std::string> problems_;
};

// The payload of message `id` in the tests: size and bytes are a function of the id.
inline size_t pattern_size(uint64_t id, size_t max_size)
{
    return 1 + (id * 2654435761u) % max_size;
}
inline void fill_pattern(uint64_t id, std::span<std::byte> out)
{
    for (size_t i = 0; i < out.size(); i++) {
        out[i] = static_cast<std::byte>((id * 31 + i * 7 + (id >> 8)) & 0xFF);
    }
}

} // namespace oracle
