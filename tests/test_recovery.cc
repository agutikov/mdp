// Recovery metrics. Part 1 drives a sender window with a fake clock and a recording observer: every
// value the window reports (retransmission latency, retries, recovery time) is a function of the
// retransmission timeout and the back-off, so the expected values are computed here from them and
// nothing depends on the speed of the machine. Part 2 (below) runs the scripted fault patterns of
// the packet filter through pairs of instances and asserts counts and conservation.
#include "check.h"

#include "blocks.h"
#include "sender_window.h"
#include "wire.h"

#include <chrono>
#include <cstdint>
#include <map>
#include <vector>

using namespace mdp;
using ms = std::chrono::milliseconds;
using ev = sender_window::event_kind;

namespace {

constexpr int64_t rto = 200; // ms

time_point T(int64_t t)
{
    return time_point{} + ms(t);
}

int64_t to_ms(std::chrono::steady_clock::duration d)
{
    return std::chrono::duration_cast<ms>(d).count();
}

// Records what a window reports.
struct recorder final : recovery_observer
{
    std::vector<int64_t> latencies;      // ms
    std::vector<uint32_t> block_retries_; // one per block
    std::vector<int64_t> recovered_;     // ms
    int unrecovered_ = 0;

    void retransmission(std::chrono::steady_clock::duration d) override { latencies.push_back(to_ms(d)); }
    void block_retries(uint32_t k) override { block_retries_.push_back(k); }
    void recovered(std::chrono::steady_clock::duration d) override { recovered_.push_back(to_ms(d)); }
    void unrecovered() override { unrecovered_++; }
};

sender_window::payload_ptr pl(size_t n = 1)
{
    buffer b(n);
    for (size_t i = 0; i < n; i++) {
        b.data()[i] = std::byte{ 7 };
    }
    return std::make_shared<const buffer>(std::move(b));
}

sender_window::params sp(uint32_t retries = 60, uint64_t block = 100)
{
    sender_window::params p;
    p.retransmission_timeout = ms(rto);
    p.max_retries = retries;
    p.delivery_timeout = ms(60'000);
    p.block_size = block;
    return p;
}

uint64_t R(uint64_t id)
{
    return wire::make_entry(wire::entry_received, id);
}

// The retries of every outcome event of `a`, by message id.
void collect(const sender_window::actions& a, std::map<msg_id, uint32_t>& retries)
{
    for (const auto& e : a.events) {
        if (e.kind == ev::received || e.kind == ev::timeout || e.kind == ev::peer_restarted) {
            retries[e.id] = e.retries;
        }
    }
}

// The wait after the k-th transmission: rto * 2^min(k, 6), the one the window uses.
int64_t wait_after(uint32_t k)
{
    return rto * (int64_t{ 1 } << std::min<uint32_t>(k, 6));
}

// 1. One datagram lost once: it is sent again one timeout after its first transmission, and the
// recovery ends with its confirmation.
void single_loss()
{
    sender_window w(sp());
    recorder rec;
    w.set_observer(&rec);
    for (msg_id id = 1; id <= 3; id++) {
        w.on_sent(id, pl(), T(0));
    }
    std::array<uint64_t, 2> got = { R(1), R(3) };
    w.on_entries(got, T(5));
    CHECK(w.poll(T(rto - 1)).retransmit.empty());
    auto a = w.poll(T(rto));
    CHECK_EQ(a.retransmit.size(), 1u);
    CHECK_EQ(a.retransmit[0].id, 2u);
    CHECK((rec.latencies == std::vector<int64_t>{ rto }));
    std::array<uint64_t, 1> late = { R(2) };
    auto done = w.on_entries(late, T(rto + 12));
    std::map<msg_id, uint32_t> retries;
    collect(done, retries);
    CHECK_EQ(retries[2], 1u);
    CHECK((rec.recovered_ == std::vector<int64_t>{ rto + 12 })); // first transmission at 0, last gap closed at 212
    CHECK_EQ(rec.unrecovered_, 0);
    CHECK(rec.block_retries_.empty()); // no message of blocks
}

// 2. A datagram lost k times waits rto, 2 rto, 4 rto ... (capped at 64 rto): the latencies are those waits.
void repeated_loss()
{
    sender_window w(sp());
    recorder rec;
    w.set_observer(&rec);
    w.on_sent(1, pl(), T(0));
    int64_t t = 0;
    std::vector<int64_t> want;
    for (uint32_t k = 1; k <= 9; k++) {
        t += wait_after(k - 1);
        CHECK(w.poll(T(t - 1)).retransmit.empty());
        CHECK_EQ(w.poll(T(t)).retransmit.size(), 1u);
        want.push_back(wait_after(k - 1));
    }
    CHECK((rec.latencies == want));
    CHECK_EQ(want.front(), rto);
    CHECK_EQ(want[1], 2 * rto);
    CHECK_EQ(want[7], 64 * rto); // the cap
    CHECK_EQ(want[8], 64 * rto);
    std::array<uint64_t, 1> e = { R(1) };
    auto a = w.on_entries(e, T(t + 3));
    CHECK_EQ(a.events[0].retries, 9u);
    CHECK((rec.recovered_ == std::vector<int64_t>{ t + 3 }));
}

// 3. A burst of 3 lost datagrams is one recovery episode that ends when the last gap closes.
void burst()
{
    sender_window w(sp());
    recorder rec;
    w.set_observer(&rec);
    for (msg_id id = 1; id <= 6; id++) {
        w.on_sent(id, pl(), T(0));
    }
    std::array<uint64_t, 3> got = { R(1), R(5), R(6) };
    w.on_entries(got, T(2));
    auto a = w.poll(T(rto));
    CHECK_EQ(a.retransmit.size(), 3u);
    CHECK((rec.latencies == std::vector<int64_t>{ rto, rto, rto }));
    std::map<msg_id, uint32_t> retries;
    for (auto [id, t] : { std::pair<msg_id, int64_t>{ 2, 230 }, { 3, 240 }, { 4, 250 } }) {
        std::array<uint64_t, 1> e = { R(id) };
        collect(w.on_entries(e, T(t)), retries);
        CHECK_EQ(rec.recovered_.size(), id == 4 ? 1u : 0u); // the episode is open until the last gap closes
    }
    CHECK((rec.recovered_ == std::vector<int64_t>{ 250 }));
    CHECK_EQ(retries[2] + retries[3] + retries[4], 3u);
    CHECK_EQ(w.pending(), 0u);
}

// 4. Two losses far apart are two episodes.
void two_episodes()
{
    sender_window w(sp());
    recorder rec;
    w.set_observer(&rec);
    w.on_sent(1, pl(), T(0));
    CHECK_EQ(w.poll(T(rto)).retransmit.size(), 1u);
    std::array<uint64_t, 1> e1 = { R(1) };
    w.on_entries(e1, T(rto + 1));
    w.on_sent(2, pl(), T(1000));
    CHECK_EQ(w.poll(T(1000 + rto)).retransmit.size(), 1u);
    std::array<uint64_t, 1> e2 = { R(2) };
    w.on_entries(e2, T(1000 + rto + 7));
    CHECK((rec.recovered_ == std::vector<int64_t>{ rto + 1, rto + 7 }));
}

// 5. An outage of T ms from the first transmission: every datagram is lost until it ends, so each message
// is sent again at rto (2^k - 1) for k = 1, 2, ...; the k that first reaches T is the last, and the recovery
// time is that instant plus the time the confirmation takes.
void outage()
{
    for (int64_t length : { 100, 300, 500, 1000, 3000 }) {
        sender_window w(sp());
        recorder rec;
        w.set_observer(&rec);
        constexpr int n = 5;
        for (msg_id id = 1; id <= n; id++) {
            w.on_sent(id, pl(), T(0));
        }
        uint32_t k = 0; // retransmissions every message needs
        int64_t at = 0;
        std::vector<int64_t> want;
        while (at < length) { // a retransmission at `at` < length is lost again
            want.insert(want.end(), n, wait_after(k));
            at += wait_after(k);
            k++;
            CHECK_EQ(w.poll(T(at)).retransmit.size(), static_cast<size_t>(n));
        }
        CHECK_EQ(at, rto * ((int64_t{ 1 } << k) - 1)); // the sum of the waits is rto (2^k - 1)
        // `at` >= length: this retransmission gets through; the confirmations arrive 4 ms later
        std::map<msg_id, uint32_t> retries;
        for (msg_id id = 1; id <= n; id++) {
            std::array<uint64_t, 1> e = { R(id) };
            collect(w.on_entries(e, T(at + 4)), retries);
        }
        for (msg_id id = 1; id <= n; id++) {
            CHECK_EQ(retries[id], k);
        }
        CHECK((rec.latencies == want));
        CHECK((rec.recovered_ == std::vector<int64_t>{ at + 4 }));
        CHECK(rec.recovered_[0] >= length);                // the outage has ended
        CHECK(rec.recovered_[0] < 2 * length + rto + 4);  // the instant before was below the outage: at < 2 length + rto
    }
}

// 6. A message given up (retry limit) leaves an unrecovered episode, and no recovery time.
void given_up()
{
    sender_window w(sp(2));
    recorder rec;
    w.set_observer(&rec);
    w.on_sent(1, pl(), T(0));
    CHECK_EQ(w.poll(T(rto)).retransmit.size(), 1u);
    CHECK_EQ(w.poll(T(rto + 2 * rto)).retransmit.size(), 1u);
    auto a = w.poll(T(3 * rto + 4 * rto)); // the third wait ends: attempts == max_retries, the message is abandoned
    CHECK_EQ(a.events.size(), 1u);
    CHECK(a.events[0].kind == ev::timeout);
    CHECK_EQ(a.events[0].retries, 2u);
    CHECK_EQ(rec.unrecovered_, 1);
    CHECK(rec.recovered_.empty());
    CHECK_EQ(rec.latencies.size(), 2u);
}

// 7. A message that never needed a retransmission starts no episode; a restart of the peer ends the
// episode of one that did as unrecovered.
void restart_and_quiet()
{
    sender_window w(sp());
    recorder rec;
    w.set_observer(&rec);
    w.on_sent(1, pl(), T(0));
    std::array<uint64_t, 1> e = { R(1) };
    auto a = w.on_entries(e, T(3));
    CHECK_EQ(a.events[0].retries, 0u);
    CHECK(rec.recovered_.empty() && rec.latencies.empty() && rec.unrecovered_ == 0);
    w.on_sent(2, pl(), T(10));
    CHECK_EQ(w.poll(T(10 + rto)).retransmit.size(), 1u);
    auto b = w.abandon_all(T(300));
    CHECK_EQ(b.events.size(), 2u); // message 1 waited for a delivered confirmation (delivery_timeout), message 2 is restarted
    std::map<msg_id, uint32_t> retries;
    collect(b, retries);
    CHECK_EQ(retries.size(), 1u);
    CHECK_EQ(retries[2], 1u);
    CHECK_EQ(rec.unrecovered_, 1);
    CHECK(rec.recovered_.empty());
}

// 8. A message of blocks: the retries of each block, and one episode for the message.
void block_message()
{
    sender_window w(sp(60, 100));
    recorder rec;
    w.set_observer(&rec);
    w.on_sent(1, pl(300), T(0)); // 3 blocks
    auto first = w.take(T(0), 10);
    CHECK_EQ(first.retransmit.size(), 3u);
    buffer bits(wire::window_bytes(3));
    std::fill(bits.data(), bits.data() + bits.size(), std::byte{ 0 });
    blocks::bit_set(bits.span(), 0);
    blocks::bit_set(bits.span(), 2);
    w.on_block_entry(1, bits.cspan(), T(3)); // block 1 was lost
    auto a = w.take(T(rto), 10);
    CHECK_EQ(a.retransmit.size(), 1u);
    CHECK_EQ(a.retransmit[0].block, 1u);
    CHECK((rec.latencies == std::vector<int64_t>{ rto }));
    blocks::bit_set(bits.span(), 1);
    auto done = w.on_block_entry(1, bits.cspan(), T(rto + 9));
    CHECK_EQ(done.events.size(), 1u);
    CHECK_EQ(done.events[0].retries, 1u);
    std::vector<uint32_t> blocks_want = { 0, 1, 0 };
    CHECK((rec.block_retries_ == blocks_want));
    CHECK((rec.recovered_ == std::vector<int64_t>{ rto + 9 }));
}

// 9. Observing changes nothing: the same script with and without an observer produces the same
// retransmissions, events and watermarks.
void observer_changes_nothing()
{
    auto run = [](bool observe) {
        sender_window w(sp(3, 100));
        recorder rec;
        if (observe) {
            w.set_observer(&rec);
        }
        std::vector<int64_t> trace;
        for (msg_id id = 1; id <= 4; id++) {
            w.on_sent(id, pl(id == 3 ? 250 : 1), T(0));
        }
        std::array<uint64_t, 1> e = { R(2) };
        for (int64_t t = 0; t <= 6000; t += 50) {
            auto p = w.poll(T(t));
            auto k = w.take(T(t), 2);
            trace.push_back(static_cast<int64_t>(p.retransmit.size() * 100 + k.retransmit.size() * 10 + p.events.size() +
                                                 k.events.size() * 1000));
            for (auto& x : p.retransmit) {
                trace.push_back(static_cast<int64_t>(x.id * 100 + x.attempt));
            }
            for (auto& x : k.retransmit) {
                trace.push_back(static_cast<int64_t>(x.id * 100 + x.block * 10 + x.attempt));
            }
            if (t == 300) {
                for (auto& x : w.on_entries(e, T(t)).events) {
                    trace.push_back(static_cast<int64_t>(x.id));
                }
            }
            trace.push_back(static_cast<int64_t>(w.watermark()));
        }
        return trace;
    };
    CHECK(run(false) == run(true));
}

} // namespace

int main()
{
    single_loss();
    repeated_loss();
    burst();
    two_episodes();
    outage();
    given_up();
    restart_and_quiet();
    block_message();
    observer_changes_nothing();
    return CHECK_RESULT();
}
