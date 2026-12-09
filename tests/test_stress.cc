// Many application threads on two instances at once: send, receive, poll_events, claim, commit, completed, take,
// release, statistics, states, connect, disconnect, blacklist, reset_peer, and a stop at a random time while the others
// go on. Run under the thread sanitizer too.
//
// What must hold in every round:
//   - a message accepted by send() or commit() gets at most one outcome, and exactly one when stop(timeout) of its
//     sender returned true;
//   - a message is received at most once, and one reported `delivered` is received unless its receiver says it dropped
//     messages at its stop (both are only checked in rounds without reset_peer(), which starts a new run of the pair);
//   - after a stop send() answers `stopped`, and every call returns.
#include "check.h"

#include "mdp/context.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <mutex>
#include <optional>
#include <random>
#include <set>
#include <span>
#include <thread>
#include <vector>

using namespace std::chrono_literals;

namespace {

mdp::config node(const std::string& extra)
{
    mdp::config c = mdp::config::from_string("log_level=off\n"
                                             "packet_retransmission_timeout=20ms\n"
                                             "retransmission_retry_limit=5\n"
                                             "max_backoff_doublings=2\n"
                                             "peer_heartbeat_delay=5ms\n" +
                                             extra);
    c.listen = mdp::resolve("127.0.0.1", "0");
    return c;
}

// What one of the two instances was told.
struct side
{
    explicit side(const mdp::config& cfg) : context(cfg) {}

    mdp::context context;
    std::atomic<mdp::peer_id> other{ 0 }; // the record of the other instance
    std::mutex mutex;
    std::set<uint64_t> accepted;              // ids to the other instance that send() took
    std::map<uint64_t, mdp::event_type> ends; // their outcomes
    std::set<uint64_t> received;              // the tags of the messages received
    uint64_t repeated_outcomes = 0;
    uint64_t repeated_messages = 0;
    std::map<uint64_t, uint64_t> tag_of; // id -> tag of what was sent
    // The batch_sender of the committing thread, which reads what is left of its outcomes after the stops.
    std::optional<mdp::batch_sender> sender;
};

struct round_plan
{
    uint32_t seed = 0;
    std::string keys;
    bool resets = false;
    bool stop_both = false;
};

void send_some(side& s, std::atomic<bool>& done, std::atomic<uint64_t>& tags, uint32_t seed)
{
    std::mt19937 rng(seed);
    std::array<std::byte, 20000> bytes{};
    while (!done) {
        const size_t size = rng() % 50 == 0 ? 1 + (rng() % bytes.size()) : 8 + (rng() % 200);
        const std::span<std::byte> payload = std::span(bytes).first(size);
        std::ranges::fill(payload, std::byte{ 3 });
        const uint64_t tag = tags.fetch_add(1);
        std::memcpy(payload.data(), &tag, std::min(size, sizeof(tag)));
        const mdp::sent_message r = s.context.send(s.other, payload);
        if (r.status == mdp::send_status::ok) {
            std::scoped_lock lock(s.mutex);
            CHECK(s.accepted.insert(r.id).second);
            if (size >= sizeof(tag)) {
                s.tag_of[r.id] = tag;
            }
        } else if (r.status == mdp::send_status::stopped) {
            return;
        } else {
            std::this_thread::sleep_for(100us);
        }
        if (rng() % 64 == 0) {
            std::this_thread::sleep_for(std::chrono::microseconds(rng() % 300));
        }
    }
}

void take_messages(side& s, std::atomic<bool>& done)
{
    std::vector<mdp::received_message> in;
    while (!done) {
        in.clear();
        s.context.receive(in, 64, 1ms);
        std::scoped_lock lock(s.mutex);
        for (const auto& m : in) {
            if (m.payload.size() >= sizeof(uint64_t)) {
                uint64_t tag = 0;
                std::memcpy(&tag, m.payload.data(), sizeof(tag));
                s.repeated_messages += s.received.insert(tag).second ? 0 : 1;
            }
        }
    }
}

// How committed messages ended; the number of ids read.
size_t read_completions(side& s, std::chrono::milliseconds timeout)
{
    std::array<mdp::completion, 8> ranges{};
    const size_t n = s.sender->completed(ranges, timeout);
    size_t ids = 0;
    std::scoped_lock lock(s.mutex);
    for (size_t i = 0; i < n; i++) {
        for (uint64_t id = ranges[i].first; id < ranges[i].first + ranges[i].count; id++) {
            s.repeated_outcomes += s.ends.emplace(id, ranges[i].outcome).second ? 0 : 1;
            ids++;
        }
    }
    return ids;
}

// Claims, writes, commits some of it and reads outcomes; now and then the sender object is closed and another opened,
// which reads what its predecessor committed.
void commit_some(side& s, std::atomic<bool>& done, std::atomic<uint64_t>& tags, uint32_t seed)
{
    std::mt19937 rng(seed);
    s.sender = s.context.open_sender(s.other);
    CHECK(s.sender.has_value());
    while (!done) {
        if (rng() % 6 == 0) { // a message of several blocks: written in place, committed whole, short, or given back
            const size_t size = 2000 + (rng() % 60000);
            mdp::claim_message_result big = s.sender->claim_message(size);
            if (big.status == mdp::send_status::stopped) {
                return;
            }
            if (big.status == mdp::send_status::ok && rng() % 8 != 0) {
                const uint64_t tag = tags.fetch_add(1);
                const auto blocks = big.claim.blocks();
                std::memset(blocks[0].data, 3, blocks[0].size);
                std::memcpy(blocks[0].data, &tag, sizeof(tag));
                const uint64_t bytes = rng() % 4 == 0 ? 8 + (rng() % (size - 8)) : 0;
                const mdp::commit_result r = s.sender->commit_message(big.claim, bytes);
                if (r.count == 1) {
                    std::scoped_lock lock(s.mutex);
                    CHECK(s.accepted.insert(r.first).second);
                    s.tag_of[r.first] = tag;
                } else if (r.status == mdp::send_status::stopped) {
                    return;
                }
            } // else: destroyed at the end of the block, uncommitted
            read_completions(s, 0ms);
            continue;
        }
        const mdp::claim_result claim = s.sender->claim(1 + (rng() % 64));
        std::vector<uint64_t> written;
        for (auto& slot : claim.slots) {
            const size_t size = 8 + (rng() % 200);
            const uint64_t tag = tags.fetch_add(1);
            std::memset(slot.data, 3, size);
            std::memcpy(slot.data, &tag, sizeof(tag));
            slot.size = static_cast<uint32_t>(size);
            written.push_back(tag);
        }
        const mdp::commit_result r = s.sender->commit(written.empty() ? 0 : rng() % (written.size() + 1));
        {
            std::scoped_lock lock(s.mutex);
            for (size_t i = 0; i < r.count; i++) {
                CHECK(s.accepted.insert(r.first + i).second);
                s.tag_of[r.first + i] = written[i];
            }
        }
        if (claim.status == mdp::send_status::stopped || r.status == mdp::send_status::stopped) {
            return;
        }
        read_completions(s, std::chrono::milliseconds(r.count == 0 ? 1 : 0));
        if (rng() % 128 == 0) {
            s.sender.reset();
            s.sender = s.context.open_sender(s.other);
            CHECK(s.sender.has_value());
        }
    }
}

// Takes views and releases them a part at a time, beside the threads that call receive().
void take_views(side& s, std::atomic<bool>& done, uint32_t seed)
{
    std::mt19937 rng(seed);
    auto receiver = s.context.open_receiver();
    CHECK(receiver.has_value());
    while (!done) {
        const auto views = receiver->take(1 + (rng() % 64), 1ms);
        {
            std::scoped_lock lock(s.mutex);
            for (const auto& v : views) {
                // A message of one datagram is its payload, a larger one its blocks (the first holds the tag).
                const std::span<const std::byte> first =
                    v.blocks.empty() ? v.payload : std::span(v.blocks[0].data, v.blocks[0].size);
                if (v.size >= sizeof(uint64_t) && first.size() >= sizeof(uint64_t)) {
                    uint64_t tag = 0;
                    std::memcpy(&tag, first.data(), sizeof(tag));
                    s.repeated_messages += s.received.insert(tag).second ? 0 : 1;
                }
            }
        }
        receiver->release(views.empty() || rng() % 4 == 0 ? receiver->held() : rng() % (receiver->held() + 1));
        if (rng() % 256 == 0) {
            receiver.reset(); // releases what it holds
            receiver = s.context.open_receiver();
        }
    }
}

void take_events(side& s, std::atomic<bool>& done)
{
    std::vector<mdp::event> events;
    while (true) {
        const bool last = done;
        events.clear();
        const size_t n = s.context.poll_events(events, 64, 1ms);
        std::scoped_lock lock(s.mutex);
        for (const auto& e : events) {
            if (e.peer == s.other) { // the messages to the third address have no part in the checks
                s.repeated_outcomes += s.ends.emplace(e.id, e.type).second ? 0 : 1;
            }
        }
        if (last && n == 0) {
            return;
        }
    }
}

// The calls that read, and those that change the table, with a third address that nobody listens on.
void poke(side& s, std::atomic<bool>& done, const mdp::endpoint& other, bool resets, uint32_t seed)
{
    std::mt19937 rng(seed);
    const mdp::endpoint nobody = mdp::resolve("127.0.0.1", std::to_string(20000 + (rng() % 1000)));
    while (!done) {
        switch (rng() % 10) {
            case 0:
                (void)s.context.stats_snapshot();
                break;
            case 1:
                (void)s.context.peers();
                (void)s.context.peer_count();
                (void)s.context.peer(s.other);
                break;
            case 2:
                (void)s.context.message_states(s.other);
                break;
            case 3:
                (void)s.context.message_state(s.other, 1 + (rng() % 1000));
                break;
            case 4:
                (void)s.context.connect(nobody);
                break;
            case 5:
                if (const auto id = s.context.connect(nobody); id != s.other) {
                    (void)s.context.send(id, std::array<std::byte, 16>{});
                    (void)s.context.disconnect(id);
                }
                break;
            case 6:
                s.context.blacklist(nobody, rng() % 2 == 0);
                break;
            case 7:
                s.other = s.context.connect(other);
                break;
            case 8:
                if (resets && rng() % 8 == 0) {
                    (void)s.context.reset_peer(other);
                } else {
                    (void)s.context.reset_peer(nobody);
                }
                break;
            default:
                (void)s.context.failed();
                break;
        }
        std::this_thread::sleep_for(std::chrono::microseconds(rng() % 500));
    }
}

void one_round(const round_plan& plan)
{
    std::mt19937 rng(plan.seed);
    side a(node(plan.keys));
    side b(node(plan.keys));
    a.context.start();
    b.context.start();
    a.other = a.context.connect(b.context.local_endpoint());
    b.other = b.context.connect(a.context.local_endpoint());

    std::atomic<bool> sending_done{ false };
    std::atomic<bool> taking_done{ false };
    std::atomic<uint64_t> tags{ 1 };
    std::vector<std::thread> senders;
    std::vector<std::thread> takers;
    for (side* s : { &a, &b }) {
        const mdp::endpoint other = (s == &a ? b : a).context.local_endpoint();
        for (int i = 0; i < 2; i++) {
            senders.emplace_back(send_some, std::ref(*s), std::ref(sending_done), std::ref(tags), rng());
        }
        senders.emplace_back(commit_some, std::ref(*s), std::ref(sending_done), std::ref(tags), rng());
        senders.emplace_back(poke, std::ref(*s), std::ref(sending_done), other, plan.resets, rng());
        takers.emplace_back(take_views, std::ref(*s), std::ref(taking_done), rng());
        takers.emplace_back(take_messages, std::ref(*s), std::ref(taking_done));
        takers.emplace_back(take_messages, std::ref(*s), std::ref(taking_done));
        takers.emplace_back(take_events, std::ref(*s), std::ref(taking_done));
    }

    std::this_thread::sleep_for(std::chrono::milliseconds(5 + (rng() % 40)));
    // The stop comes while the other threads go on.
    side& first = rng() % 2 == 0 ? a : b;
    side& second = &first == &a ? b : a;
    bool second_clean = false;
    std::thread other_stop;
    if (plan.stop_both) {
        other_stop = std::thread([&] { second_clean = second.context.stop(500ms); });
    }
    const bool first_clean = first.context.stop(500ms);
    if (plan.stop_both) {
        other_stop.join();
    }
    sending_done = true;
    for (auto& t : senders) {
        t.join();
    }
    if (!plan.stop_both) {
        second_clean = second.context.stop(500ms);
    }
    taking_done = true;
    for (auto& t : takers) {
        t.join();
    }

    for (auto [s, other, clean] : { std::tuple<side*, side*, bool>{ &first, &second, first_clean },
                                    std::tuple<side*, side*, bool>{ &second, &first, second_clean } }) {
        CHECK(s->context.send(s->other, std::array<std::byte, 8>{}).status == mdp::send_status::stopped);
        CHECK(!s->context.failed());
        CHECK(s->sender->claim(1).status == mdp::send_status::stopped);
        while (read_completions(*s, 0ms) != 0) {
        }
        CHECK_EQ(s->repeated_outcomes, uint64_t{ 0 });
        size_t without = 0;
        for (const uint64_t id : s->accepted) {
            without += s->ends.contains(id) ? 0 : 1;
        }
        if (clean) {
            CHECK_EQ(without, size_t{ 0 });
        }
        if (!plan.resets) {
            CHECK_EQ(other->repeated_messages, uint64_t{ 0 });
            const bool dropped = other->context.stats_snapshot().counters.messages_dropped_at_stop != 0;
            size_t missing = 0;
            for (const auto& [id, tag] : s->tag_of) {
                const auto end = s->ends.find(id);
                if (end != s->ends.end() && end->second == mdp::event_type::delivered && !other->received.contains(tag)) {
                    missing++;
                }
            }
            if (!dropped) {
                CHECK_EQ(missing, size_t{ 0 });
            }
        }
        if (std::getenv("MDP_STRESS_VERBOSE") != nullptr) {
            std::printf("seed %u: accepted %zu, outcomes %zu, without %zu, clean %d, received %zu\n",
                        plan.seed,
                        s->accepted.size(),
                        s->ends.size(),
                        without,
                        clean ? 1 : 0,
                        s->received.size());
        }
    }
}

} // namespace

int main(int argc, char** argv)
{
    const uint32_t rounds = argc > 1 ? static_cast<uint32_t>(std::atoi(argv[1])) : 60;
    const std::array<std::string, 5> keys{ "",
                                           "engine_idle=sleep",
                                           "engine_idle=spin",
                                           "send_wait=no_gather",
                                           "max_rx_queue=64\nmax_pending_events=100000\nmax_datagrams_in_flight=32" };
    for (uint32_t i = 0; i < rounds; i++) {
        one_round({ .seed = i + 1, .keys = keys[i % keys.size()], .resets = i % 3 == 2, .stop_both = i % 4 == 3 });
    }
    return CHECK_RESULT();
}
