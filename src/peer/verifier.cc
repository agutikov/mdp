#include "verifier.h"

#include <algorithm>

namespace peer {

uint64_t verifier::hash(uint32_t src, int cls, uint64_t seq, uint32_t size)
{
    uint64_t x = (static_cast<uint64_t>(src) << 32 | static_cast<uint64_t>(cls) << 31 | size) * 0x9E3779B97F4A7C15ull;
    x ^= seq * 0xBF58476D1CE4E5B9ull;
    x = (x ^ (x >> 30)) * 0xBF58476D1CE4E5B9ull;
    x = (x ^ (x >> 27)) * 0x94D049BB133111EBull;
    return x ^ (x >> 31);
}

verdict verifier::check(mdp::peer_id from, std::span<const std::byte> in, payload::header& h)
{
    auto problem = payload::check(in, verify_, h);
    std::lock_guard<std::mutex> lock(m_);
    t_.messages++;
    if (problem != payload::problem::none) {
        t_.mismatches++;
        if (problem == payload::problem::bad_crc || problem == payload::problem::bad_fill ||
            problem == payload::problem::bad_size) {
            t_.mismatch_crc++;
        } else {
            t_.mismatch_other++;
        }
        return verdict::mismatch;
    }
    if (!verify_) {
        // Nothing is tracked: only the kinds the peer itself needs are told apart.
        if (h.k == payload::kind::eos) {
            t_.eos_sources++;
            return verdict::control;
        }
        t_.ok++;
        t_.ok_bytes += in.size();
        return verdict::ok;
    }
    // A peer is one source.
    auto [it, fresh] = peer_src_.emplace(from, h.src);
    if (!fresh && it->second != h.src) {
        t_.mismatches++;
        t_.mismatch_other++;
        return verdict::mismatch;
    }
    stream_key key{ h.src, h.k == payload::kind::response ? 1 : 0 };
    stream_state& s = streams_[key];
    if (h.k == payload::kind::eos) {
        if (s.eos) {
            t_.duplicates++;
            s.duplicates++;
            return verdict::duplicate;
        }
        s.eos = true;
        s.eos_count = h.ref_seq;
        t_.eos_sources++;
        return verdict::control;
    }
    if (h.seq == 0 || (s.eos && h.seq > s.eos_count)) {
        if (s.eos && h.seq != 0) {
            s.beyond_eos++;
        }
        t_.mismatches++;
        t_.mismatch_other++;
        return verdict::mismatch;
    }
    if (h.seq < s.next || s.ahead.count(h.seq)) {
        s.duplicates++;
        t_.duplicates++;
        return verdict::duplicate;
    }
    if (h.seq == s.next) {
        s.next++;
        while (!s.ahead.empty() && *s.ahead.begin() == s.next) {
            s.ahead.erase(s.ahead.begin());
            s.next++;
        }
    } else {
        s.ahead.insert(h.seq);
    }
    s.max_seen = std::max(s.max_seen, h.seq);
    s.received++;
    s.bytes += in.size();
    uint64_t d = hash(h.src, key.cls, h.seq, h.size);
    s.digest += d;
    t_.digest += d;
    t_.ok++;
    t_.ok_bytes += in.size();
    return verdict::ok;
}

void verifier::forget_peer(mdp::peer_id from)
{
    std::lock_guard<std::mutex> lock(m_);
    peer_src_.erase(from);
}

verifier_totals verifier::totals() const
{
    std::lock_guard<std::mutex> lock(m_);
    return t_;
}

std::map<stream_key, stream_state> verifier::streams() const
{
    std::lock_guard<std::mutex> lock(m_);
    return streams_;
}

bool verifier::complete(uint64_t sources) const
{
    std::lock_guard<std::mutex> lock(m_);
    if (!verify_) {
        return t_.eos_sources >= sources;
    }
    uint64_t announced = 0, deficit = 0;
    for (const auto& [k, s] : streams_) {
        if (s.eos) {
            announced++;
            deficit += s.received >= s.eos_count ? 0 : s.eos_count - s.received;
        }
    }
    // A message that arrived damaged cannot be told from which stream it was:
    // it accounts for one missing message of any stream.
    return announced >= sources && deficit <= t_.mismatches;
}

uint64_t verifier::sources_seen() const
{
    std::lock_guard<std::mutex> lock(m_);
    std::set<uint32_t> srcs;
    for (const auto& [k, s] : streams_) {
        srcs.insert(k.src);
    }
    return srcs.size();
}

} // namespace peer
