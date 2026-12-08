// Recovery metrics. Part 1 drives a sender window with a fake clock and a recording observer: every
// value the window reports (retransmission latency, retries, recovery time) is a function of the
// retransmission timeout and the back-off, so the expected values are computed here from them and
// nothing depends on the speed of the machine. Part 2 (below) runs the scripted fault patterns of
// the packet filter through pairs of instances and asserts counts and conservation.
#include "check.h"

#include "blocks.h"
#include "mdp/context.h"
#include "mdp/filter.h"
#include "raw_packets.h"
#include "sender_window.h"
#include "wire.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <map>
#include <thread>
#include <vector>

using namespace std::chrono_literals;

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
    std::vector<int64_t> latencies;       // ms
    std::vector<uint32_t> block_retries_; // one per block
    std::vector<int64_t> recovered_;      // ms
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
        if (e.kind == ev::delivered || e.kind == ev::timeout || e.kind == ev::peer_restarted) {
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
        CHECK(rec.recovered_[0] >= length);              // the outage has ended
        CHECK(rec.recovered_[0] < 2 * length + rto + 4); // the instant before was below the outage: at < 2 length + rto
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
    CHECK_EQ(b.events.size(), 1u); // message 1 was confirmed and is not kept, message 2 is restarted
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

// ---- part 2: the scripted fault patterns of the packet filter --------------------------------------

// The verdicts of a scripted filter on a sequence of datagrams, by position.
std::vector<mdp::filter_verdict> verdicts(const mdp::loss_filter& f, const std::vector<mdp::buffer>& datagrams)
{
    auto hook = f.hook();
    mdp::endpoint ep = mdp::resolve("127.0.0.1", "9");
    std::vector<mdp::filter_verdict> out;
    for (const auto& d : datagrams) {
        out.push_back(hook(mdp::filter_direction::tx, ep, d.cspan()));
    }
    return out;
}

mdp::buffer data_datagram(uint64_t id)
{
    return raw::datagram(0, id, raw::filled(8, 1).cspan());
}

mdp::buffer service_datagram()
{
    return raw::datagram(wire::flag_service | wire::service_confirmation, 0, raw::words({ 0, 0 }).cspan());
}

// Positions (1-based, among the data datagrams) that got the verdict `pick`.
template<class F>
std::vector<int> positions(const std::vector<mdp::filter_verdict>& v, const std::vector<mdp::buffer>& d, F pick)
{
    std::vector<int> out;
    int p = 0;
    for (size_t i = 0; i < v.size(); i++) {
        const bool data = !(static_cast<uint8_t>(d[i].data()[0]) & 0x80);
        p += data ? 1 : 0;
        if (data && pick(v[i])) {
            out.push_back(p);
        }
    }
    return out;
}

void filter_scripts()
{
    // 20 data datagrams with a service datagram between each: the service ones are not counted.
    std::vector<mdp::buffer> d;
    for (uint64_t i = 1; i <= 20; i++) {
        d.push_back(data_datagram(i));
        d.push_back(service_datagram());
    }
    auto dropped = [](const mdp::filter_verdict& v) { return v.drop; };
    auto with = [&](mdp::fault_rule r) {
        mdp::loss_filter_config fc;
        fc.tx_script = { r };
        mdp::loss_filter f(fc);
        auto v = verdicts(f, d);
        return std::make_tuple(v, f.tx_counts());
    };
    using A = mdp::fault_action;
    {
        auto [v, c] = with({ A::drop, 3, 1, 0, 0us }); // single drop
        CHECK((positions(v, d, dropped) == std::vector<int>{ 3 }));
        CHECK_EQ(c.dropped, 1u);
        CHECK_EQ(c.seen, 40u);
        CHECK(c.first_drop_ns > 0 && c.last_drop_ns == c.first_drop_ns);
    }
    {
        auto [v, c] = with({ A::drop, 4, 3, 0, 0us }); // burst of 3
        CHECK((positions(v, d, dropped) == std::vector<int>{ 4, 5, 6 }));
        CHECK_EQ(c.dropped, 3u);
    }
    {
        auto [v, c] = with({ A::drop, 5, 1, 5, 0us }); // every 5th
        CHECK((positions(v, d, dropped) == std::vector<int>{ 5, 10, 15, 20 }));
    }
    {
        auto [v, c] = with({ A::drop, 2, 2, 7, 0us }); // 2 of every 7 from the 2nd
        CHECK((positions(v, d, dropped) == std::vector<int>{ 2, 3, 9, 10, 16, 17 }));
    }
    {
        auto [v, c] = with({ A::duplicate, 3, 1, 3, 250us }); // duplicate every 3rd, the copy 250 us behind
        auto dup = [](const mdp::filter_verdict& x) { return x.duplicate; };
        CHECK((positions(v, d, dup) == std::vector<int>{ 3, 6, 9, 12, 15, 18 }));
        CHECK_EQ(c.duplicated, 6u);
        for (size_t i = 0; i < v.size(); i++) {
            CHECK(!v[i].drop);
            CHECK(!v[i].duplicate || v[i].duplicate_delay == 250us);
        }
    }
    {
        auto [v, c] = with({ A::delay, 2, 1, 4, 40ms }); // a reorder window: every 4th from the 2nd held back 40 ms
        auto held = [](const mdp::filter_verdict& x) { return x.delay == 40ms; };
        CHECK((positions(v, d, held) == std::vector<int>{ 2, 6, 10, 14, 18 }));
        CHECK_EQ(c.delayed, 5u);
    }
    {
        // the same script gives the same verdicts: nothing random is drawn
        mdp::loss_filter_config fc;
        fc.tx_script = { { A::drop, 3, 1, 0, 0us } };
        fc.rx_script = { { A::drop, 1, 2, 0, 0us } };
        mdp::loss_filter f(fc);
        auto hook = f.hook();
        mdp::endpoint ep = mdp::resolve("127.0.0.1", "9");
        CHECK(hook(mdp::filter_direction::rx, ep, d[0].cspan()).drop); // rx position 1
        CHECK(hook(mdp::filter_direction::rx, ep, d[2].cspan()).drop); // rx position 2
        CHECK(!hook(mdp::filter_direction::rx, ep, d[4].cspan()).drop);
        CHECK(!hook(mdp::filter_direction::tx, ep, d[0].cspan()).drop); // tx position 1
        CHECK_EQ(f.rx_counts().dropped, 2u);
        CHECK_EQ(f.tx_counts().dropped, 0u);
    }
}

// An outage drops every datagram, of any class, from the first data datagram for its length. The
// test only asserts what cannot depend on speed: the datagram that starts it is dropped (the outage is
// long against the time between two calls), nothing is dropped before it, and the drops end.
void filter_outage()
{
    mdp::loss_filter_config fc;
    fc.tx_outage = 600ms;
    mdp::loss_filter f(fc);
    auto hook = f.hook();
    mdp::endpoint ep = mdp::resolve("127.0.0.1", "9");
    auto service = service_datagram();
    auto data = data_datagram(1);
    CHECK(!hook(mdp::filter_direction::tx, ep, service.cspan()).drop); // before the first data datagram
    const auto start = std::chrono::steady_clock::now();
    CHECK(hook(mdp::filter_direction::tx, ep, data.cspan()).drop);
    CHECK(hook(mdp::filter_direction::tx, ep, service.cspan()).drop);
    bool open = false;
    for (int i = 0; i < 6000 && !open; i++) { // 60 s at most
        std::this_thread::sleep_for(10ms);
        open = !hook(mdp::filter_direction::tx, ep, service.cspan()).drop;
    }
    CHECK(open);
    CHECK(std::chrono::steady_clock::now() - start >= 600ms); // never earlier than its length
    CHECK(!hook(mdp::filter_direction::tx, ep, data_datagram(2).cspan()).drop);
    CHECK_EQ(f.rx_counts().dropped, 0u);
    CHECK(f.tx_counts().dropped >= 2u);
    CHECK(f.tx_counts().last_drop_ns >= f.tx_counts().first_drop_ns);
}

// A sender `a` whose filter runs the script, a receiver `b`; the application sends `n` messages as fast as
// it can and waits, counter by counter, until the messages are confirmed (and `until` holds).
struct outcome
{
    mdp::stats a, b;
    mdp::loss_filter_counts tx;
    int received = 0;
};

template<class F>
bool wait_for(F pred, std::chrono::milliseconds limit = 60s)
{
    const auto end = std::chrono::steady_clock::now() + limit;
    while (std::chrono::steady_clock::now() < end) {
        if (pred()) {
            return true;
        }
        std::this_thread::sleep_for(2ms);
    }
    return pred();
}

mdp::config pattern_config(int rto_ms)
{
    mdp::config cfg =
        mdp::config::from_string("peer_heartbeat_delay=10ms\nretransmission_retry_limit=60\nrecovery_histograms=true");
    cfg.packet_retransmission_timeout = ms(rto_ms);
    cfg.listen = mdp::resolve("127.0.0.1", "0");
    cfg.log.level = spdlog::level::err;
    return cfg;
}

template<class Until>
outcome run_pattern(const mdp::loss_filter_config& fc, int rto_ms, int n, size_t size, Until until)
{
    mdp::loss_filter filter(fc);
    mdp::config ca = pattern_config(rto_ms), cb = pattern_config(rto_ms);
    ca.filter = filter.hook();
    mdp::context a(ca), b(cb);
    a.start();
    b.start();
    mdp::buffer payload(size);
    std::fill(payload.span().begin(), payload.span().end(), std::byte{ 0x33 });
    const mdp::peer_id to = a.connect(b.local_endpoint());
    outcome out;
    for (int i = 0; i < n;) {
        if (a.send(to, payload.cspan()).status == mdp::send_status::ok) {
            i++;
        }
    }
    std::vector<mdp::received_message> got;
    auto settled = [&] {
        got.clear();
        out.received += static_cast<int>(b.receive(got, 1024, 0ms));
        const auto sa = a.stats_snapshot();
        return out.received >= n &&
               sa.counters.messages_confirmed + sa.counters.messages_timed_out >= static_cast<uint64_t>(n) &&
               until(sa, b.stats_snapshot());
    };
    CHECK(wait_for(settled));
    a.stop();
    b.stop();
    out.a = a.stats_snapshot();
    out.b = b.stats_snapshot();
    out.tx = filter.tx_counts();
    return out;
}

// Data datagrams that arrived for a message the receiver already had or that the sender's watermark had passed.
uint64_t late_copies(const mdp::stats& b)
{
    return b.counters.duplicates_dropped + b.counters.stale_dropped;
}

const auto no_wait = [](const mdp::stats&, const mdp::stats&) { return true; };

// The invariants every pattern holds, whatever it did.
void common(const outcome& o, int n)
{
    const auto& ca = o.a.counters;
    const auto& cb = o.b.counters;
    const uint64_t N = static_cast<uint64_t>(n);
    // sent = confirmed + timed out + outstanding, and what was confirmed is what the receiver's application got.
    CHECK_EQ(N, ca.messages_confirmed + ca.messages_timed_out + ca.messages_peer_restarted + o.a.gauges.pending_transmissions);
    CHECK_EQ(ca.messages_timed_out, 0u);
    CHECK_EQ(o.a.gauges.pending_transmissions, 0u);
    CHECK_EQ(cb.messages_delivered, ca.messages_confirmed);
    CHECK_EQ(cb.messages_delivered, N);
    CHECK_EQ(o.received, n);
    // what the library decided to send, the filter's verdicts and what was handed to the kernel
    // (a batch that stop() interrupts between the decision and the kernel call leaves its datagrams uncounted
    // as sent: here at most the heartbeat and a confirmation of the idle sender)
    const uint64_t kernel = ca.tx_decided_packets - ca.filter_tx_dropped + ca.filter_duplicated;
    CHECK(ca.tx_packets <= kernel && kernel - ca.tx_packets <= 2);
    CHECK_EQ(ca.filter_tx_dropped, o.tx.dropped);
    CHECK_EQ(ca.filter_duplicated, o.tx.duplicated);
    CHECK(ca.tx_decided_retransmission_packets >= ca.retransmissions_data);
    // the distributions agree with the counters: one retry sample per message, their sum the retransmissions
    CHECK(o.a.recovery_histograms && o.b.recovery_histograms);
    const auto& r = o.a.recovery;
    CHECK_EQ(r.retry_count.count, N);
    CHECK_EQ(r.retry_count.sum, ca.tx_decided_retransmission_packets);
    CHECK_EQ(r.retransmission_latency.count, ca.tx_decided_retransmission_packets);
    CHECK_EQ(r.episodes_unrecovered, 0u);
    CHECK_EQ(o.b.recovery.reorder_distance.count, cb.reordered_seen);
    CHECK_EQ(o.a.peers.size(), 1u);
    CHECK_EQ(o.a.peers[0].recovery.retry_count.sum, r.retry_count.sum);
    CHECK_EQ(o.a.peers[0].recovery.recovery_time.count, r.recovery_time.count);
    CHECK_EQ(cb.window_anomalies + ca.window_anomalies, 0u);
}

constexpr uint64_t slack_ns = 5'000'000'000; // an upper bound for a time only to catch a runaway, not a measurement

// The times the library reports for retransmissions or recoveries are at least what the timeouts say: the
// largest at least `largest`, all together at least `total`; and none is above `most` plus a generous slack.
void times_within(const mdp::latency_summary& s, uint64_t largest, uint64_t total, uint64_t most)
{
    CHECK(s.max_ns >= largest);
    CHECK(s.sum_ns >= total);
    CHECK(s.max_ns <= most + slack_ns);
}
void times_within(const mdp::latency_summary& s, uint64_t at_least, uint64_t at_most)
{
    times_within(s, at_least, at_least, at_most);
}

// A. a single datagram lost: the 3rd of 10
void pattern_single_drop()
{
    constexpr int N = 10, rto_ms = 400;
    mdp::loss_filter_config fc;
    fc.tx_script = { { mdp::fault_action::drop, 3, 1, 0, 0us } };
    auto o = run_pattern(fc, rto_ms, N, 100, no_wait);
    common(o, N);
    const auto& ca = o.a.counters;
    const auto& r = o.a.recovery;
    CHECK_EQ(ca.filter_tx_dropped, 1u);
    CHECK_EQ(ca.tx_decided_retransmission_packets, 1u);
    CHECK_EQ(ca.retransmissions_data, 1u);
    CHECK_EQ(ca.tx_data_packets, static_cast<uint64_t>(N)); // 10 first sends and 1 resend, one dropped
    CHECK_EQ(r.retry_count.max, 1u);                        // {0: 9, 1: 1}
    CHECK_EQ(r.retry_count.p50, 0u);
    CHECK_EQ(r.retry_count.sum, 1u);
    CHECK_EQ(r.recovery_time.count, 1u);
    times_within(r.retransmission_latency, rto_ms * 1'000'000ull, rto_ms * 1'000'000ull);
    times_within(r.recovery_time, rto_ms * 1'000'000ull, rto_ms * 1'000'000ull);
    CHECK_EQ(r.block_retry_count.count, 0u); // no message of blocks
    // the receiver: the resend arrives behind the 7 messages sent after the lost one
    CHECK_EQ(o.b.counters.reordered_seen, 1u);
    CHECK_EQ(o.b.recovery.reorder_distance.sum, 7u);
    CHECK_EQ(o.b.recovery.reorder_distance.max, 7u);
    CHECK_EQ(late_copies(o.b), 0u);
}

// B. a burst of 3: messages 4, 5, 6 of 12 are lost, and are one recovery episode
void pattern_burst()
{
    constexpr int N = 12, rto_ms = 400;
    mdp::loss_filter_config fc;
    fc.tx_script = { { mdp::fault_action::drop, 4, 3, 0, 0us } };
    auto o = run_pattern(fc, rto_ms, N, 100, no_wait);
    common(o, N);
    const auto& r = o.a.recovery;
    CHECK_EQ(o.a.counters.filter_tx_dropped, 3u);
    CHECK_EQ(o.a.counters.tx_decided_retransmission_packets, 3u);
    CHECK_EQ(r.retry_count.sum, 3u); // {0: 9, 1: 3}
    CHECK_EQ(r.retry_count.max, 1u);
    CHECK_EQ(r.retransmission_latency.count, 3u);
    CHECK_EQ(r.recovery_time.count, 1u); // one episode for the burst
    times_within(r.recovery_time, rto_ms * 1'000'000ull, rto_ms * 1'000'000ull);
    CHECK_EQ(o.b.counters.reordered_seen, 3u);
    CHECK_EQ(o.b.recovery.reorder_distance.sum, 8u + 7u + 6u); // 12 - 4, 12 - 5, 12 - 6
    CHECK_EQ(o.b.recovery.reorder_distance.max, 8u);
}

// C. every 4th data datagram lost, the resends included. Position p of the filter is dropped when p % 4 == 0, so
// the kept datagrams are those the messages need: the n-th kept one is at n + floor((n - 1) / 3). For 40
// messages that is position 53: 13 datagrams are dropped and 13 resent. In order, message m (a multiple of 4
// up to 40) is resent in round 1 at positions 41..50; positions 44 and 48 (messages 16 and 32) are lost again;
// round 2 (2 timeouts later) sends 16 and 32 at positions 51 and 52, and 52 is lost; round 3 (4 timeouts later)
// sends 32 at position 53. The retries per message are {0: 30, 1: 8, 2: 1, 3: 1}.
void pattern_periodic_drop()
{
    constexpr int N = 40, p = 4, rto_ms = 200;
    mdp::loss_filter_config fc;
    fc.tx_script = { { mdp::fault_action::drop, p, 1, p, 0us } };
    auto o = run_pattern(fc, rto_ms, N, 100, no_wait);
    common(o, N);
    const uint64_t last_position = N + (N - 1) / (p - 1);
    const uint64_t drops = last_position / p;
    const auto& ca = o.a.counters;
    const auto& r = o.a.recovery;
    CHECK_EQ(last_position, 53u);
    CHECK_EQ(drops, 13u);
    CHECK_EQ(ca.filter_tx_dropped, drops);
    CHECK_EQ(ca.tx_decided_retransmission_packets, drops);
    CHECK_EQ(ca.retransmissions_data, drops - 3u);          // the resends at positions 44, 48 and 52 were dropped
    CHECK_EQ(ca.tx_data_packets, static_cast<uint64_t>(N)); // N + resends - drops
    CHECK_EQ(r.retry_count.sum, drops);
    CHECK_EQ(r.retry_count.max, 3u);
    CHECK_EQ(r.retry_count.p50, 0u);
    CHECK_EQ(r.retry_count.p95, 2u); // sorted: 30 zeros, 8 ones, one 2, one 3: the sample of rank 38 is the 2
    // the waits: 10 of 1 timeout, 2 of 2, 1 of 4: at least 18 timeouts in all, the longest 4
    times_within(r.retransmission_latency, 4ull * rto_ms * 1'000'000, 18ull * rto_ms * 1'000'000, 4ull * rto_ms * 1'000'000);
    CHECK_EQ(r.recovery_time.count, 1u); // 32 stays pending until round 3: one episode of at least 1 + 2 + 4 timeouts
    times_within(r.recovery_time, 7ull * rto_ms * 1'000'000, 7ull * rto_ms * 1'000'000);
    CHECK(r.recovery_time.sum_ns >= 7ull * rto_ms * 1'000'000);
    // the receiver: every message that was lost at least once arrives behind a higher id, except the highest (40)
    CHECK_EQ(o.b.counters.reordered_seen, 9u);
}

// D. an outage of 1000 ms with a timeout of 200 ms: resends at 200, 600 and 1400 ms after the first transmission
// (rto * (2^k - 1)); the first that is not before the end of the outage is the 3rd, so every message is sent
// 3 times again, the first send and the first two resends are dropped, and the recovery takes at least 1400 ms.
void pattern_outage()
{
    constexpr int N = 8, rto_ms = 200, outage_ms = 1000;
    int k = 0;
    int64_t at = 0;
    while (at < outage_ms) {
        at += rto_ms * (int64_t{ 1 } << k++);
    }
    CHECK_EQ(k, 3);
    CHECK_EQ(at, 1400);
    mdp::loss_filter_config fc;
    fc.tx_outage = ms(outage_ms);
    auto o = run_pattern(fc, rto_ms, N, 100, no_wait);
    common(o, N);
    const auto& ca = o.a.counters;
    const auto& r = o.a.recovery;
    CHECK_EQ(ca.tx_decided_retransmission_packets, static_cast<uint64_t>(N * k));
    CHECK(ca.filter_tx_dropped >=
          static_cast<uint64_t>(
              N * k)); // the first send and the first k - 1 resends of every message, and the service datagrams of the outage
    CHECK_EQ(r.retry_count.sum, static_cast<uint64_t>(N * k));
    CHECK_EQ(r.retry_count.max, static_cast<uint64_t>(k)); // {3: 8}
    CHECK_EQ(r.retry_count.p50, static_cast<uint64_t>(k));
    CHECK_EQ(r.recovery_time.count, 1u);
    times_within(r.recovery_time, at * 1'000'000ull, at * 1'000'000ull); // never shorter than the outage: at >= outage_ms
    // the waits of every message: 200, 400, 800 ms
    times_within(r.retransmission_latency,
                 800ull * 1'000'000,
                 static_cast<uint64_t>(N) * (200 + 400 + 800) * 1'000'000,
                 800ull * 1'000'000);
    CHECK_EQ(o.b.counters.reordered_seen, 0u); // resent in id order
}

// E. a duplicate of every 3rd data datagram: copies are neither retransmissions nor recoveries
void pattern_duplicates()
{
    constexpr int N = 12, rto_ms = 1000;
    mdp::loss_filter_config fc;
    fc.tx_script = { { mdp::fault_action::duplicate, 3, 1, 3, 0us } };
    auto o = run_pattern(fc, rto_ms, N, 100, [](const mdp::stats&, const mdp::stats& b) { return late_copies(b) >= 4; });
    common(o, N);
    const auto& ca = o.a.counters;
    CHECK_EQ(ca.filter_duplicated, 4u);
    CHECK_EQ(ca.tx_data_packets, static_cast<uint64_t>(N + 4));
    CHECK_EQ(ca.tx_decided_retransmission_packets, 0u);
    CHECK_EQ(ca.retransmissions_data, 0u);
    CHECK_EQ(o.a.recovery.retry_count.sum, 0u);
    CHECK_EQ(o.a.recovery.retry_count.max, 0u);
    CHECK_EQ(o.a.recovery.recovery_time.count, 0u);
    CHECK_EQ(o.a.recovery.retransmission_latency.count, 0u);
    CHECK_EQ(late_copies(o.b), 4u); // each copy arrives for a message already there (or already below the watermark)
    CHECK_EQ(o.b.counters.rx_data_packets, static_cast<uint64_t>(N + 4));
    CHECK_EQ(o.b.counters.messages_delivered, static_cast<uint64_t>(N)); // delivered once each
}

// F. a reorder window: every 4th datagram from the 2nd is held back for 100 ms, against a timeout of 1 s
void pattern_reorder_window()
{
    constexpr int N = 12, rto_ms = 1000;
    mdp::loss_filter_config fc;
    fc.tx_script = { { mdp::fault_action::delay, 2, 1, 4, 100ms } };
    auto o = run_pattern(fc, rto_ms, N, 100, no_wait);
    common(o, N);
    CHECK_EQ(o.a.counters.filter_delayed, 3u);
    CHECK_EQ(o.a.counters.tx_decided_retransmission_packets, 0u);
    CHECK_EQ(o.a.recovery.recovery_time.count, 0u);
    // 2, 6 and 10 arrive behind 12: distances 10, 6 and 2
    CHECK_EQ(o.b.counters.reordered_seen, 3u);
    CHECK_EQ(o.b.recovery.reorder_distance.count, 3u);
    CHECK_EQ(o.b.recovery.reorder_distance.sum, 10u + 6u + 2u);
    CHECK_EQ(o.b.recovery.reorder_distance.max, 10u);
    CHECK_EQ(late_copies(o.b), 0u);
}

// G. a spurious retransmission: the first datagram is held back for 3 timeouts, so the sender sends it again after
// one, the resend is confirmed, and the original arrives later as a duplicate of a message that is already there.
void pattern_spurious()
{
    constexpr int N = 3, rto_ms = 300;
    mdp::loss_filter_config fc;
    fc.tx_script = { { mdp::fault_action::delay, 1, 1, 0, ms(3 * rto_ms) } };
    auto o = run_pattern(fc, rto_ms, N, 100, [](const mdp::stats&, const mdp::stats& b) { return late_copies(b) >= 1; });
    common(o, N);
    const auto& ca = o.a.counters;
    CHECK_EQ(ca.tx_decided_retransmission_packets, 1u);
    CHECK_EQ(ca.filter_duplicated, 0u);
    CHECK_EQ(o.a.recovery.retry_count.sum, 1u);
    CHECK_EQ(o.a.recovery.recovery_time.count, 1u);
    // the receiver's late copies (the original arrives below the watermark the confirmation moved), less the copies the
    // filter made (none), are the spurious retransmissions
    CHECK_EQ(late_copies(o.b) - ca.filter_duplicated, ca.tx_decided_retransmission_packets);
}

// H. a message of 8 blocks, two blocks lost: the retries are per block, the recovery one episode
void pattern_blocks()
{
    constexpr int N = 2, rto_ms = 300;
    mdp::loss_filter_config fc;
    fc.tx_script = { { mdp::fault_action::drop, 2, 2, 0, 0us } }; // blocks 1 and 2 of the first message
    auto o = run_pattern(fc, rto_ms, N, 8 * 1024, no_wait);       // 8 blocks of the default block size, 1024 bytes
    common(o, N);
    const auto& ca = o.a.counters;
    const auto& r = o.a.recovery;
    CHECK_EQ(ca.blocks_retransmitted, 2u);
    CHECK_EQ(ca.tx_decided_retransmission_packets, 2u);
    CHECK_EQ(r.retry_count.count, static_cast<uint64_t>(N));
    CHECK_EQ(r.retry_count.sum, 2u); // message 1: 2, message 2: 0
    CHECK_EQ(r.retry_count.max, 2u);
    CHECK_EQ(r.block_retry_count.count, 16u); // 8 blocks of each message
    CHECK_EQ(r.block_retry_count.sum, 2u);
    CHECK_EQ(r.block_retry_count.max, 1u);
    CHECK_EQ(r.recovery_time.count, 1u);
    times_within(r.recovery_time, rto_ms * 1'000'000ull, rto_ms * 1'000'000ull);
}

} // namespace

// An episode begins with a retransmission after a whole timeout, so none is recorded as shorter than one, however the
// confirmation that ends it and the round that sends the message again fall. One message at a time with a timeout near the
// round trip (the other side holds what it sends for 1 to 3 ms) while another thread keeps reading the sender's state.
void an_episode_is_never_shorter_than_the_timeout()
{
    config c = config::from_string("listen=127.0.0.1:0\npacket_retransmission_timeout=3ms\nrecovery_histograms=true");
    c.log.level = spdlog::level::off;
    config rc = c;
    std::atomic<uint64_t> n{ 0 };
    rc.filter = [&n](filter_direction d, const endpoint&, std::span<const std::byte>) {
        filter_verdict v;
        if (d == filter_direction::tx) {
            v.delay = std::chrono::microseconds(1000 + (n++ * 397) % 2000);
        }
        return v;
    };
    context a(c);
    context b(rc);
    a.start();
    b.start();
    const auto peer = a.connect(b.local_endpoint());
    std::atomic<bool> done{ false };
    std::thread asker([&] {
        while (!done) {
            (void)a.stats_snapshot();
            std::this_thread::sleep_for(100us);
        }
    });
    const std::array<std::byte, 100> payload{};
    constexpr uint64_t timeout_ns = 3'000'000;
    uint64_t count = 0;
    uint64_t sum = 0;
    uint64_t episodes = 0;
    uint64_t short_ones = 0;
    const auto end = std::chrono::steady_clock::now() + 1500ms;
    std::vector<received_message> in;
    while (std::chrono::steady_clock::now() < end) {
        const auto sent = a.send(peer, std::span(payload));
        CHECK(sent.status == send_status::ok);
        const std::array<msg_id, 1> ids{ sent.id };
        const auto give_up = std::chrono::steady_clock::now() + 5s;
        while (std::chrono::steady_clock::now() < give_up) {
            in.clear();
            b.receive(in, 16, 0ms);
            const auto s = a.message_states(peer, ids);
            if (s[0] != message_status::queued && s[0] != message_status::sent) {
                break;
            }
            std::this_thread::sleep_for(50us);
        }
        const auto taken = a.stats_snapshot().recovery.recovery_time;
        if (taken.count == count + 1) {
            episodes++;
            short_ones += taken.sum_ns - sum < timeout_ns ? 1 : 0;
        }
        count = taken.count;
        sum = taken.sum_ns;
    }
    done = true;
    asker.join();
    CHECK(episodes > 0);
    CHECK_EQ(short_ones, uint64_t{ 0 });
}

int main(int argc, char** argv)
{
    if (argc > 1) { // one pattern by name, for debugging
        const std::string which = argv[1];
        if (which == "single")
            pattern_single_drop();
        if (which == "burst")
            pattern_burst();
        if (which == "periodic")
            pattern_periodic_drop();
        if (which == "outage")
            pattern_outage();
        if (which == "dup")
            pattern_duplicates();
        if (which == "reorder")
            pattern_reorder_window();
        if (which == "spurious")
            pattern_spurious();
        if (which == "blocks")
            pattern_blocks();
        return CHECK_RESULT();
    }
    single_loss();
    repeated_loss();
    burst();
    two_episodes();
    outage();
    given_up();
    restart_and_quiet();
    block_message();
    observer_changes_nothing();
    filter_scripts();
    filter_outage();
    pattern_single_drop();
    pattern_burst();
    pattern_periodic_drop();
    pattern_outage();
    pattern_duplicates();
    pattern_reorder_window();
    pattern_spurious();
    pattern_blocks();
    an_episode_is_never_shorter_than_the_timeout();
    return CHECK_RESULT();
}
