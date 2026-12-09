// Two contexts in one process talking over loopback through seeded packet
// filters (loss, duplication, reordering); the receiving application verifies
// every payload and everything is held to the oracle (tests/oracle/oracle.h). Either end may use the batch calls
// (mdp/batch.h) in place of send() and receive().
#pragma once

#include "check.h"

#include "mdp/buffer.h"
#include "mdp/context.h"
#include "mdp/filter.h"
#include "oracle/oracle.h"

#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <deque>
#include <mutex>
#include <set>
#include <string>
#include <thread>
#include <vector>

namespace lossy {

using namespace std::chrono_literals;

struct test_case
{
    std::string name;
    double loss = 0;      // per datagram, each direction
    double duplicate = 0; // per datagram, each direction
    double reorder = 0;   // per datagram, each direction
    int messages = 1000;
    size_t max_size = 1024;
    size_t rx_queue = 16384;   // delivery queue limit of the receiver (the memory of the queue is taken at the start)
    int consumer_delay_us = 0; // the application is slow
    int sender_threads = 1;
    int consumer_threads = 1;
    uint64_t seed = 1;
    // Messages of exactly this size (0: sizes between 9 and max_size, a function of the tag).
    size_t fixed_size = 0;
    uint32_t retry_limit = 80;
    // Configuration of both contexts in addition to the common one ("key=value" lines).
    std::string config;
    // The batch calls (mdp/batch.h): the first sending thread claims and commits, the first consumer takes views and
    // releases them; the other threads of each use send() and receive().
    bool batch_send = false;
    bool batch_receive = false;
};

template<class F>
inline bool wait_for(F pred, std::chrono::milliseconds limit)
{
    auto end = std::chrono::steady_clock::now() + limit;
    while (std::chrono::steady_clock::now() < end) {
        if (pred()) {
            return true;
        }
        std::this_thread::sleep_for(2ms);
    }
    return pred();
}

// Payload: the sender's tag (8 bytes) followed by a pattern of the tag.
inline mdp::buffer make_payload(uint64_t tag, size_t max_size, size_t fixed_size = 0)
{
    size_t n = fixed_size ? fixed_size : 8 + oracle::pattern_size(tag, max_size - 8);
    mdp::buffer b(n);
    for (int i = 0; i < 8; i++) {
        b.data()[i] = static_cast<std::byte>(tag >> (8 * i));
    }
    oracle::fill_pattern(tag, b.span().subspan(8));
    return b;
}

inline bool payload_ok(std::span<const std::byte> p, size_t max_size, size_t fixed_size = 0)
{
    if (fixed_size && p.size() != fixed_size) {
        return false;
    }
    if (p.size() < 9) {
        return false;
    }
    uint64_t tag = 0;
    for (int i = 0; i < 8; i++) {
        tag |= static_cast<uint64_t>(static_cast<uint8_t>(p[i])) << (8 * i);
    }
    mdp::buffer expect(p.size() - 8);
    oracle::fill_pattern(tag, expect.span());
    return (fixed_size || p.size() == 8 + oracle::pattern_size(tag, max_size - 8)) &&
           std::memcmp(p.data() + 8, expect.data(), expect.size()) == 0;
}

inline mdp::config node_config(const test_case& c, uint64_t seed_offset, mdp::loss_filter& filter, size_t rx_queue)
{
    mdp::config cfg = mdp::config::from_string("packet_retransmission_timeout=10ms\n"
                                               "peer_heartbeat_delay=5ms\n"
                                               "log_level=warn\n" +
                                               c.config);
    cfg.retransmission_retry_limit = c.retry_limit;
    cfg.listen = mdp::resolve("127.0.0.1", "0");
    cfg.max_rx_queue = rx_queue;
    (void)seed_offset;
    cfg.filter = filter.hook();
    return cfg;
}

struct outcome
{
    bool ok = true;
    std::string summary;
};

// Runs one case; failed checks are reported with CHECK (and the case name).
inline outcome run(const test_case& c)
{
    outcome out;
    mdp::loss_filter_config fc;
    fc.tx_drop = fc.rx_drop = 0; // loss is applied once per datagram: on the way out
    fc.tx_drop = c.loss;
    fc.tx_duplicate = c.duplicate / 2;
    fc.rx_duplicate = c.duplicate / 2;
    fc.tx_reorder = c.reorder / 2;
    fc.rx_reorder = c.reorder / 2;
    fc.max_reorder_delay = 20ms;
    fc.seed = c.seed * 2;
    mdp::loss_filter fa(fc);
    fc.seed = c.seed * 2 + 1;
    mdp::loss_filter fb(fc);

    mdp::context a(node_config(c, 0, fa, 16384));
    mdp::context b(node_config(c, 1, fb, c.rx_queue));
    a.start();
    b.start();
    mdp::peer_id pb = a.connect(b.local_endpoint());
    mdp::peer_id pa = b.connect(a.local_endpoint());
    (void)pa;

    oracle::reliable_channel orc;
    std::atomic<bool> senders_done{ false };
    std::atomic<bool> senders_committed{ false };
    std::atomic<bool> stop_all{ false };
    std::atomic<int> payload_errors{ 0 };
    std::atomic<int> sent_count{ 0 };

    // receiving application(s)
    const auto consume = [&](uint64_t id, std::span<const std::byte> payload) {
        if (!payload_ok(payload, c.max_size, c.fixed_size)) {
            payload_errors++;
        }
        orc.received(0, id, payload);
        if (c.consumer_delay_us) {
            std::this_thread::sleep_for(std::chrono::microseconds(c.consumer_delay_us));
        }
    };
    std::vector<std::thread> consumers;
    for (int t = 0; t < c.consumer_threads; t++) {
        if (t == 0 && c.batch_receive) {
            // Views are held over later takes and released a part at a time; each is read when it is taken and again just
            // before it is released.
            consumers.emplace_back([&] {
                auto receiver = b.open_receiver();
                std::deque<std::pair<mdp::received_view, uint64_t>> held; // the view and the hash of what it held
                mdp::buffer flat;
                // The bytes of a view: its payload, or its blocks gathered into `flat`.
                const auto bytes_of = [&](const mdp::received_view& v) -> std::span<const std::byte> {
                    if (v.blocks.size() <= 1) {
                        return v.blocks.empty() ? v.payload : std::span<const std::byte>(v.blocks[0].data, v.blocks[0].size);
                    }
                    if (flat.capacity() < v.size) {
                        flat = mdp::buffer(v.size);
                    }
                    flat.resize(v.size);
                    if (mdp::linearize(v, flat.span()) != v.size) {
                        payload_errors++;
                    }
                    return flat.cspan();
                };
                while (!stop_all) {
                    const auto views = receiver->take(32, held.empty() ? 20ms : 1ms);
                    for (const auto& v : views) {
                        held.emplace_back(v, oracle::fnv(bytes_of(v)));
                        consume(v.id, bytes_of(v));
                    }
                    size_t n = views.empty() ? held.size() : held.size() - std::min<size_t>(held.size(), views.size() % 7);
                    for (size_t i = 0; i < n; i++) {
                        if (oracle::fnv(bytes_of(held[i].first)) != held[i].second) {
                            payload_errors++;
                        }
                    }
                    if (receiver->release(n) != n) {
                        payload_errors++;
                    }
                    held.erase(held.begin(), held.begin() + static_cast<std::ptrdiff_t>(n));
                }
            });
            continue;
        }
        consumers.emplace_back([&] {
            std::vector<mdp::received_message> in;
            while (!stop_all) {
                in.clear();
                b.receive(in, 32, 20ms);
                for (auto& m : in) {
                    consume(m.id, m.payload.cspan());
                }
            }
        });
    }
    // the outcomes of the sender: the events of send(), the completions of commit()
    std::mutex em;
    std::set<uint64_t> delivered_ev, timeout_ev;
    int event_errors = 0;
    const auto ended = [&](mdp::event_type type, uint64_t id) { // `em` is held
        bool fresh = false; // the pair neither restarts nor closes in these runs, and loopback carries every block size
        if (type == mdp::event_type::delivered) {
            fresh = delivered_ev.insert(id).second && !timeout_ev.contains(id);
        } else if (type == mdp::event_type::timeout) {
            fresh = timeout_ev.insert(id).second && !delivered_ev.contains(id);
            orc.timed_out(0, id);
        }
        event_errors += fresh ? 0 : 1; // an outcome is reported once
    };
    std::thread events([&] {
        std::vector<mdp::event> ev;
        while (!stop_all) {
            ev.clear();
            a.poll_events(ev, 4096, 20ms);
            std::lock_guard<std::mutex> l(em);
            for (auto& e : ev) {
                ended(e.type, e.id);
            }
        }
    });

    // sending application(s)
    auto t0 = std::chrono::steady_clock::now();
    std::vector<std::thread> senders;
    std::atomic<int> next_tag{ 1 };
    // The thread that claims and commits reads its completions too, until the run ends.
    const auto send_batches = [&] {
        auto sender = a.open_sender(pb);
        std::array<mdp::completion, 16> ranges{};
        const auto read = [&](std::chrono::milliseconds timeout) {
            const size_t k = sender->completed(ranges, timeout);
            std::lock_guard<std::mutex> l(em);
            for (size_t i = 0; i < k; i++) {
                for (uint64_t id = ranges[i].first; id < ranges[i].first + ranges[i].count; id++) {
                    ended(ranges[i].outcome, id);
                }
            }
        };
        std::vector<mdp::buffer> payloads;
        if (c.max_size > 1000 || c.fixed_size > 1000) { // messages of several blocks, written in place
            for (;;) {
                const int tag = next_tag++;
                if (tag > c.messages) {
                    break;
                }
                const mdp::buffer p = make_payload(static_cast<uint64_t>(tag), c.max_size, c.fixed_size);
                for (;;) {
                    mdp::claim_message_result m = sender->claim_message(p.size());
                    if (m.status == mdp::send_status::queue_full) {
                        read(1ms);
                        continue;
                    }
                    if (m.status != mdp::send_status::ok) {
                        std::fprintf(stderr, "DBG claim_message(%zu) status %d\n", p.size(), static_cast<int>(m.status));
                        payload_errors++;
                        return;
                    }
                    size_t at = 0;
                    for (const mdp::block_span& blk : m.claim.blocks()) {
                        std::memcpy(blk.data, p.data() + at, blk.size);
                        at += blk.size;
                    }
                    const mdp::commit_result done = sender->commit_message(m.claim);
                    if (done.status != mdp::send_status::ok || done.count != 1) {
                        payload_errors++;
                        return;
                    }
                    orc.sent(0, done.first, p.cspan());
                    sent_count++;
                    break;
                }
                read(0ms);
            }
            senders_committed = true;
            while (!stop_all) {
                read(5ms);
                if (!stop_all) {
                    std::this_thread::sleep_for(1ms);
                }
            }
            return;
        }
        for (unsigned turn = 0;; turn++) {
            const mdp::claim_result claim = sender->claim(1 + (turn * 7) % 62);
            if (claim.status == mdp::send_status::queue_full) {
                read(1ms);
                continue;
            }
            if (claim.status != mdp::send_status::ok) {
                payload_errors++;
                return;
            }
            payloads.clear();
            for (auto& slot : claim.slots) {
                const int tag = next_tag++;
                if (tag > c.messages) {
                    break;
                }
                payloads.push_back(make_payload(static_cast<uint64_t>(tag), c.max_size, c.fixed_size));
                std::memcpy(slot.data, payloads.back().data(), payloads.back().size());
                slot.size = static_cast<uint32_t>(payloads.back().size());
            }
            const mdp::commit_result done = sender->commit(payloads.size());
            if (done.status != mdp::send_status::ok || done.count != payloads.size()) {
                payload_errors++;
                return;
            }
            for (size_t i = 0; i < done.count; i++) {
                orc.sent(0, done.first + i, payloads[i].cspan());
                sent_count++;
            }
            read(0ms);
            if (next_tag > c.messages) {
                break;
            }
        }
        senders_committed = true;
        while (!stop_all) {
            read(5ms);
            if (!stop_all) {
                std::this_thread::sleep_for(1ms);
            }
        }
    };
    for (int t = 0; t < c.sender_threads; t++) {
        if (t == 0 && c.batch_send) {
            senders.emplace_back(send_batches);
            continue;
        }
        senders.emplace_back([&] {
            for (;;) {
                int tag = next_tag++;
                if (tag > c.messages) {
                    return;
                }
                mdp::buffer p = make_payload(static_cast<uint64_t>(tag), c.max_size, c.fixed_size);
                for (;;) {
                    // the oracle must know the id of a message before it can arrive
                    mdp::sent_message r = a.send(pb, p.cspan());
                    if (r.status == mdp::send_status::ok) {
                        orc.sent(0, r.id, p.cspan());
                        sent_count++;
                        break;
                    }
                    if (r.status != mdp::send_status::queue_full) {
                        payload_errors++;
                        return;
                    }
                    std::this_thread::sleep_for(1ms);
                }
            }
        });
    }
    for (size_t t = c.batch_send ? 1 : 0; t < senders.size(); t++) {
        senders[t].join();
    }
    if (c.batch_send && !wait_for([&] { return senders_committed.load() || payload_errors != 0; }, 180s)) {
        CHECK(false);
    }
    senders_done = true;

    const auto limit = 180s;
    bool all_in = wait_for([&] { return orc.received_count() >= static_cast<size_t>(c.messages); }, limit);
    bool drained = wait_for(
        [&] {
            auto s = a.stats_snapshot();
            auto r = b.stats_snapshot();
            std::lock_guard<std::mutex> l(em);
            return s.gauges.pending_transmissions == 0 && s.gauges.pending_confirmations == 0 &&
                   r.gauges.pending_confirmations == 0 && r.gauges.delivery_queue_length == 0 &&
                   delivered_ev.size() + timeout_ev.size() >= static_cast<size_t>(c.messages);
        },
        limit);
    auto elapsed = std::chrono::steady_clock::now() - t0;
    std::this_thread::sleep_for(50ms);
    stop_all = true;
    if (c.batch_send) {
        senders[0].join();
    }
    for (auto& t : consumers) {
        t.join();
    }
    events.join();

    auto sa = a.stats_snapshot();
    auto sb = b.stats_snapshot();
    auto fail = [&](const std::string& what) {
        std::fprintf(stderr, "case '%s': %s\n", c.name.c_str(), what.c_str());
        out.ok = false;
        CHECK(false);
    };
    if (!all_in) {
        fail("not every message reached the application");
    }
    if (!drained) {
        fail("state did not drain to zero (pending " + std::to_string(sa.gauges.pending_transmissions) + " conf A " +
             std::to_string(sa.gauges.pending_confirmations) + " conf B " + std::to_string(sb.gauges.pending_confirmations) +
             " queue " + std::to_string(sb.gauges.delivery_queue_length) + ")");
    }
    for (auto& p : orc.verify(true)) {
        fail("oracle: " + p);
    }
    if (payload_errors != 0) {
        fail("payload pattern wrong or send failed");
    }
    {
        std::lock_guard<std::mutex> l(em);
        if (event_errors != 0) {
            fail("an event was produced twice");
        }
        if (delivered_ev.size() != static_cast<size_t>(c.messages) || !timeout_ev.empty()) {
            fail("delivered events " + std::to_string(delivered_ev.size()) + ", timeouts " + std::to_string(timeout_ev.size()));
        }
    }
    if (orc.received_count() != static_cast<size_t>(c.messages) ||
        sb.counters.messages_delivered != static_cast<uint64_t>(c.messages)) {
        fail("delivered " + std::to_string(sb.counters.messages_delivered) + " of " + std::to_string(c.messages));
    }
    if (sa.peers.at(0).ccmid != static_cast<uint64_t>(c.messages)) {
        fail("watermark of the sender " + std::to_string(sa.peers.at(0).ccmid));
    }
    if (!wait_for([&] { return b.stats_snapshot().peers.at(0).pccmid == static_cast<uint64_t>(c.messages); }, 10s)) {
        fail("the receiver never learned the final watermark");
    }
    if (sa.counters.window_anomalies != 0 || sb.counters.window_anomalies != 0) {
        fail("window anomalies");
    }
    // (with few messages the seeded drops may all fall on service datagrams, the hello among them)
    if (c.loss > 0 && c.messages >= 500 && sa.counters.retransmissions_data == 0) {
        fail("loss without retransmissions");
    }
    if (c.duplicate > 0 && sb.counters.duplicates_dropped + sb.counters.stale_dropped == 0) {
        fail("duplication without duplicates dropped");
    }
    // the filter really dropped what it was asked to
    auto tx = fa.tx_counts();
    if (c.loss > 0 && tx.seen > 400) {
        double rate = static_cast<double>(tx.dropped) / static_cast<double>(tx.seen);
        double sigma = std::sqrt(c.loss * (1 - c.loss) / static_cast<double>(tx.seen));
        if (std::fabs(rate - c.loss) > 6 * sigma + 0.002) {
            fail("drop rate " + std::to_string(rate) + " differs from " + std::to_string(c.loss));
        }
    }
    char line[512];
    std::snprintf(line,
                  sizeof(line),
                  "%-28s n=%-6d %6.2fs  A: tx_data=%llu retx=%llu ignored=%llu | B: dup=%llu stale=%llu rxq_full=%llu "
                  "reordered=%llu | filter A tx drop=%llu/%llu",
                  c.name.c_str(),
                  c.messages,
                  std::chrono::duration<double>(elapsed).count(),
                  (unsigned long long)sa.counters.tx_data_packets,
                  (unsigned long long)sa.counters.retransmissions_data,
                  (unsigned long long)sa.counters.confirmations_ignored,
                  (unsigned long long)sb.counters.duplicates_dropped,
                  (unsigned long long)sb.counters.stale_dropped,
                  (unsigned long long)sb.counters.rx_queue_full,
                  (unsigned long long)sb.counters.reordered_seen,
                  (unsigned long long)tx.dropped,
                  (unsigned long long)tx.seen);
    out.summary = line;
    a.stop();
    b.stop();
    return out;
}

} // namespace lossy
