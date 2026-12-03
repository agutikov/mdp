#pragma once

// Receiver-side verification: every message is checked on its own (magic, size,
// checksum, fill) and against its source's stream: duplicates, missing
// sequence numbers, announced end of stream.

#include "payload.h"

#include <cstdint>
#include <map>
#include <mutex>
#include <set>
#include <span>

namespace peer {

// What the receiver tells one sender by: the library peer number for mdp_peer, a connection or an address for the others.
using source_ref = uint64_t;

enum class verdict
{
    ok,        // a good message; `h` is its header
    control,   // an end-of-stream marker (good)
    mismatch,  // the message is not what a peer sends
    duplicate, // seen before (a good copy)
};

struct stream_key
{
    uint32_t src = 0;
    int cls = 0; // 0: data and request messages, 1: responses
    bool operator<(const stream_key& o) const { return src != o.src ? src < o.src : cls < o.cls; }
};

struct stream_state
{
    uint64_t next = 1;        // every seq below it was seen
    std::set<uint64_t> ahead; // seen seqs above next
    uint64_t max_seen = 0;
    uint64_t received = 0; // distinct good messages
    uint64_t bytes = 0;
    uint64_t duplicates = 0;
    uint64_t digest = 0; // sum over the good messages of a hash of (src, class, seq, size); the fill is a function of these
    bool eos = false;
    uint64_t eos_count = 0; // the sender's own count, when eos
    uint64_t beyond_eos = 0;

    uint64_t expected() const { return eos ? eos_count : max_seen; }
    uint64_t missing() const
    {
        uint64_t e = expected();
        return received >= e ? 0 : e - received;
    }
    bool complete() const { return eos && received >= eos_count; }
};

struct verifier_totals
{
    uint64_t messages = 0; // everything handed to check()
    uint64_t ok = 0;       // good load messages (data, request, response), once each
    uint64_t ok_bytes = 0;
    uint64_t mismatches = 0;
    uint64_t mismatch_crc = 0;   // the checksum or the fill is wrong, or the size
    uint64_t mismatch_other = 0; // magic, kind, source of a peer, seq 0, beyond the announced end
    uint64_t duplicates = 0;
    uint64_t eos_sources = 0;
    uint64_t digest = 0;
};

class verifier
{
public:
    explicit verifier(bool verify) : verify_(verify) {}

    // Checks one received message. `h` is valid for ok, control and duplicate.
    verdict check(source_ref from, std::span<const std::byte> in, payload::header& h);

    // The peer started a new run: its next message may come from another source.
    void forget_peer(source_ref from);

    verifier_totals totals() const;
    std::map<stream_key, stream_state> streams() const;
    // Every stream that announced its end has received everything (a message
    // that arrived damaged stands for one that is missing), and at least
    // `sources` sources announced it.
    bool complete(uint64_t sources) const;
    // Distinct sources (of any class) seen.
    uint64_t sources_seen() const;

private:
    static uint64_t hash(uint32_t src, int cls, uint64_t seq, uint32_t size);

    bool verify_;
    mutable std::mutex m_;
    std::map<stream_key, stream_state> streams_;
    std::map<source_ref, uint32_t> peer_src_;
    verifier_totals t_;
};

} // namespace peer
