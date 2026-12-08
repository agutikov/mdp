// The configuration keys that size an instance or bound what it does in one round of a thread (config.h), at work:
//
//   1. what the socket calls are given: the receive slots of one recvmmsg(), the datagrams of one round of the sender
//      thread and of one peer in it (data, confirmation entries, closing notices), computed in the comments;
//   2. what a packet filter may hold of what is received;
//   3. invariance: the reliable channel of the oracle under loss, duplication and reordering, with each key at the
//      smallest, a middle and the largest value of its range, and all of them together: every message delivered
//      once, every one confirmed, whatever the sizes. A small value makes a run slow (one datagram per system call or
//      per round), never wrong.
//
// sendmmsg() and recvmmsg() are defined in this executable, which takes precedence over libc's for the library as
// well: they see what each call is given, can hold the engine inside a send call, so that what a test queues
// meanwhile is all there at its next round, and can keep the receive call from taking anything, so that what a test
// sends meanwhile is all taken by one call.
#include "lossy_harness.h"

#include "mdp/context.h"
#include "raw_packets.h"
#include "wire.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cerrno>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <cstdio>
#include <dlfcn.h>
#include <map>
#include <mutex>
#include <netinet/in.h>
#include <set>
#include <string>
#include <sys/socket.h>
#include <thread>
#include <vector>

using namespace std::chrono_literals;

namespace {

// One datagram handed to sendmmsg().
struct outgoing
{
    int port = 0; // of its destination
    uint8_t flags = 0;
    uint64_t id = 0;             // the id word of the header
    std::vector<uint64_t> words; // the payload of a service datagram

    bool data() const { return (flags & mdp::wire::flag_service) == 0; }
    bool service(uint8_t type) const { return !data() && (flags & mdp::wire::flag_service_type_mask) == type; }
};

struct socket_calls
{
    std::mutex m;
    std::condition_variable cv;
    bool closed = false;  // a sendmmsg() call waits until it is opened
    bool holding = false; // a call is waiting
    bool recording = false;
    std::vector<std::vector<outgoing>> rounds; // the datagrams of each recorded call
    std::atomic<bool> deaf{ false };           // recvmmsg() takes nothing

    std::atomic<unsigned> least_recv_slots{ ~0U }, most_recv_slots{ 0 }, most_send_batch{ 0 };

    void reset_extremes()
    {
        least_recv_slots = ~0U;
        most_recv_slots = 0;
        most_send_batch = 0;
    }
};

socket_calls calls;

void raise_to(std::atomic<unsigned>& a, unsigned v)
{
    unsigned seen = a.load();
    while (seen < v && !a.compare_exchange_weak(seen, v)) {
    }
}

void lower_to(std::atomic<unsigned>& a, unsigned v)
{
    unsigned seen = a.load();
    while (seen > v && !a.compare_exchange_weak(seen, v)) {
    }
}

// The datagram of a message whose header is iovec `at`: a message holds one, or with UDP_SEGMENT one for every pair.
outgoing read_datagram(const msghdr& m, size_t at)
{
    outgoing d;
    d.port = ntohs(static_cast<const sockaddr_in*>(m.msg_name)->sin_port);
    const auto* header = static_cast<const std::byte*>(m.msg_iov[at].iov_base);
    d.flags = static_cast<uint8_t>(header[0]);
    d.id = mdp::wire::get_u64(std::span<const std::byte, 8>(header, 8)) & mdp::wire::id_mask;
    if (!d.data()) {
        const auto* payload = static_cast<const std::byte*>(m.msg_iov[at + 1].iov_base);
        for (size_t i = 0; i + 8 <= m.msg_iov[at + 1].iov_len; i += 8) {
            d.words.push_back(mdp::wire::get_u64(std::span<const std::byte, 8>(payload + i, 8)));
        }
    }
    return d;
}

} // namespace

extern "C" int sendmmsg(int fd, struct mmsghdr* msgs, unsigned vlen, int flags)
{
    static auto real = reinterpret_cast<int (*)(int, struct mmsghdr*, unsigned, int)>(dlsym(RTLD_NEXT, "sendmmsg"));
    unsigned datagrams = 0;
    for (unsigned i = 0; i < vlen; i++) {
        datagrams += static_cast<unsigned>(msgs[i].msg_hdr.msg_iovlen / 2);
    }
    raise_to(calls.most_send_batch, datagrams);
    {
        std::unique_lock lock(calls.m);
        if (calls.closed) {
            calls.holding = true;
            calls.cv.notify_all();
            calls.cv.wait(lock, [] { return !calls.closed; });
            calls.holding = false;
        } else if (calls.recording) {
            auto& round = calls.rounds.emplace_back();
            for (unsigned i = 0; i < vlen; i++) {
                for (size_t at = 0; at < msgs[i].msg_hdr.msg_iovlen; at += 2) {
                    round.push_back(read_datagram(msgs[i].msg_hdr, at));
                }
            }
        }
    }
    return real(fd, msgs, vlen, flags);
}

extern "C" int recvmmsg(int fd, struct mmsghdr* msgs, unsigned vlen, int flags, struct timespec* to)
{
    static auto real =
        reinterpret_cast<int (*)(int, struct mmsghdr*, unsigned, int, struct timespec*)>(dlsym(RTLD_NEXT, "recvmmsg"));
    lower_to(calls.least_recv_slots, vlen);
    raise_to(calls.most_recv_slots, vlen);
    if (calls.deaf) {
        errno = EAGAIN;
        return -1;
    }
    return real(fd, msgs, vlen, flags, to);
}

namespace {

template<class F>
bool wait_for(F pred, std::chrono::milliseconds limit = 30s)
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

mdp::config quiet_config(const std::string& keys)
{
    // Nothing is sent by a timer within a test: what goes out is what the test caused.
    mdp::config c =
        mdp::config::from_string("peer_heartbeat_delay=60s;packet_retransmission_timeout=60s;log_level=error;" + keys);
    c.listen = mdp::resolve("127.0.0.1", "0");
    return c;
}

mdp::endpoint endpoint_of(const raw::socket_to& s)
{
    return mdp::resolve("127.0.0.1", std::to_string(s.port));
}

// Holds the engine of a context in its next sendmmsg() call, which the heartbeat that answers `from` causes.
void hold_sender(raw::socket_to& from)
{
    std::this_thread::sleep_for(100ms); // what was due has gone out
    {
        std::scoped_lock lock(calls.m);
        calls.closed = true;
    }
    from.send(raw::confirmation(0, {}, 0).cspan()); // it does not know us: a hello is due
    std::unique_lock lock(calls.m);
    CHECK(calls.cv.wait_for(lock, 30s, [] { return calls.holding; }));
}

// Lets the held call go and records the calls that follow it.
void release_sender()
{
    std::scoped_lock lock(calls.m);
    calls.rounds.clear();
    calls.recording = true;
    calls.closed = false;
    calls.cv.notify_all();
}

std::vector<std::vector<outgoing>> recorded()
{
    std::scoped_lock lock(calls.m);
    return calls.rounds;
}

void stop_recording()
{
    std::scoped_lock lock(calls.m);
    calls.recording = false;
}

// ---- 1. the socket calls ---------------------------------------------------------------------------

// The slots every recvmmsg() is given: receive_slots, and with receive_coalescing 64 of them at most.
unsigned receive_vlen(size_t slots, bool coalescing)
{
    return static_cast<unsigned>(coalescing ? std::min<size_t>(slots, 64) : slots);
}

// 100 datagrams wait in the socket when the engine starts: it takes them in calls of receive_vlen(), so in
// ceil(100 / receive_vlen()) calls.
void receive_calls(size_t slots, bool coalescing)
{
    calls.reset_extremes();
    mdp::context a(
        quiet_config("receive_slots=" + std::to_string(slots) + ";receive_coalescing=" + (coalescing ? "true" : "false")));
    const unsigned vlen = receive_vlen(slots, coalescing);
    raw::socket_to r(a.local_endpoint());
    const auto junk = raw::filled(8, 0); // shorter than a header: counted as malformed, nothing else
    for (int i = 0; i < 100; i++) {
        r.send(junk.cspan());
    }
    a.start();
    CHECK(wait_for([&] { return a.stats_snapshot().counters.rx_packets == 100; }));
    const auto s = a.stats_snapshot();
    CHECK_EQ(s.io.recvmmsg_datagrams, 100u);
    CHECK_EQ(s.io.recvmmsg_calls, (100 + vlen - 1) / vlen);
    a.stop();
    CHECK_EQ(calls.least_recv_slots.load(), vlen);
    CHECK_EQ(calls.most_recv_slots.load(), vlen);
}

// send_slots=6, max_data_datagrams_per_peer=4, two peers A (the lower id) and B with 10 messages of one datagram
// queued for each: a round serves the peers in the order of their ids until the slots are used up.
//
//   round   A sends   B sends
//     1       1-4       1-2
//     2       5-8       3-4
//     3       9-10      5-8
//     4                 9-10
void rounds_of_the_sender()
{
    mdp::context a(quiet_config("send_slots=6;max_data_datagrams_per_peer=4"));
    raw::socket_to ra(a.local_endpoint()), rb(a.local_endpoint());
    a.start();
    const auto pa = a.connect(endpoint_of(ra));
    const auto pb = a.connect(endpoint_of(rb));
    ra.send(raw::confirmation(0, {}, a.incarnation()).cspan());
    rb.send(raw::confirmation(0, {}, a.incarnation()).cspan());
    CHECK(wait_for([&] { return a.stats_snapshot().counters.rx_packets == 2; }));
    hold_sender(ra);
    const auto payload = raw::filled(100, 1);
    for (int i = 0; i < 10; i++) {
        CHECK(a.send(pa, payload.cspan()).status == mdp::send_status::ok);
        CHECK(a.send(pb, payload.cspan()).status == mdp::send_status::ok);
    }
    release_sender();
    CHECK(wait_for([&] { return a.stats_snapshot().counters.tx_data_packets == 20; }));
    stop_recording();

    std::vector<std::array<std::vector<uint64_t>, 2>> got;
    for (const auto& round : recorded()) {
        std::array<std::vector<uint64_t>, 2> ids;
        for (const auto& d : round) {
            if (d.data()) {
                ids[d.port == ra.port ? 0 : 1].push_back(d.id);
            }
        }
        if (!ids[0].empty() || !ids[1].empty()) {
            got.push_back(ids);
        }
    }
    const std::vector<std::array<std::vector<uint64_t>, 2>> want{
        { { { 1, 2, 3, 4 }, { 1, 2 } } },
        { { { 5, 6, 7, 8 }, { 3, 4 } } },
        { { { 9, 10 }, { 5, 6, 7, 8 } } },
        { { {}, { 9, 10 } } },
    };
    CHECK(got == want);
    a.stop();
}

// Sends the data messages `first` to `last` of the raw peer. The socket of the context holds them while it takes
// nothing (calls.deaf).
void send_data(raw::socket_to& r, uint64_t first, uint64_t last)
{
    const auto payload = raw::filled(8, 3);
    for (uint64_t id = first; id <= last; id++) {
        r.send(raw::datagram(0, id, payload.cspan()).cspan());
    }
}

// Lets the receive call take what waits, and records the send calls that follow.
void hear_and_record()
{
    {
        std::scoped_lock lock(calls.m);
        calls.rounds.clear();
        calls.recording = true;
    }
    calls.deaf = false;
}

// How many datagrams `is` accepts each recorded call carried, for the calls that carried any.
template<class F>
std::vector<size_t> per_round(F is)
{
    std::vector<size_t> n;
    for (const auto& round : recorded()) {
        const auto k = static_cast<size_t>(std::ranges::count_if(round, is));
        if (k != 0) {
            n.push_back(k);
        }
    }
    return n;
}

// 1000 received messages wait for their entries: 126 entries a datagram of 1 KiB, so 8 datagrams, at most
// max_confirmation_datagrams_per_peer of them a round.
void confirmations_of_a_round(size_t limit, const std::vector<size_t>& want)
{
    // Without coalescing one receive call takes all 1000, which the engine handles before it sends.
    mdp::context a(quiet_config("receive_coalescing=false;max_confirmation_datagrams_per_peer=" + std::to_string(limit)));
    raw::socket_to r(a.local_endpoint());
    a.start();
    r.send(raw::confirmation(0, {}, a.incarnation()).cspan());
    CHECK(wait_for([&] { return a.peer_count() == 1; }));
    std::this_thread::sleep_for(100ms); // what was due has gone out
    calls.deaf = true;
    std::this_thread::sleep_for(10ms); // a receive call that was under way has returned
    send_data(r, 1, 1000);
    hear_and_record();
    const auto entries = [] {
        std::set<uint64_t> ids;
        for (const auto& round : recorded()) {
            for (const auto& d : round) {
                for (size_t i = 2; d.service(mdp::wire::service_confirmation) && i < d.words.size(); i++) {
                    ids.insert(d.words[i] & mdp::wire::id_mask);
                }
            }
        }
        return ids.size();
    };
    CHECK(wait_for([&] { return entries() == 1000; }));
    stop_recording();
    CHECK(per_round([](const outgoing& d) { return d.service(mdp::wire::service_confirmation) && d.words.size() > 2; }) ==
          want);
    a.stop();
}

// A closing instance refuses 1000 new messages: a closing notice of 1 KiB names 127 ids, so 8 notices, at most
// max_closing_datagrams_per_peer of them a round. Whatever the limit, the application gets what was confirmed (id 1),
// every refused id is named, and the stop ends once the peer's watermark has passed them.
void notices_of_a_round(size_t limit, const std::vector<size_t>& want)
{
    mdp::context a(quiet_config("receive_coalescing=false;max_closing_datagrams_per_peer=" + std::to_string(limit)));
    raw::socket_to r(a.local_endpoint());
    a.start();
    r.send(raw::confirmation(0, {}, a.incarnation()).cspan());
    CHECK(wait_for([&] { return a.peer_count() == 1; }));
    r.send(raw::datagram(0, 1, raw::filled(8, 1).cspan()).cspan());
    CHECK(wait_for([&] { return a.stats_snapshot().counters.messages_received == 1; }));
    std::this_thread::sleep_for(100ms);
    calls.deaf = true;
    bool stopped = false;
    std::thread stopper([&] { stopped = a.stop(60s, 60s); });
    std::this_thread::sleep_for(100ms); // closing has begun and the first notice, which names nothing, has gone
    send_data(r, 2, 1001);
    hear_and_record();
    const auto refused = [] {
        std::set<uint64_t> ids;
        for (const auto& round : recorded()) {
            for (const auto& d : round) {
                for (size_t i = 1; d.service(mdp::wire::service_closing) && i < d.words.size(); i++) {
                    ids.insert(d.words[i] & mdp::wire::id_mask);
                }
            }
        }
        return ids;
    };
    CHECK(wait_for([&] { return refused().size() == 1000; }));
    stop_recording();
    CHECK(per_round([](const outgoing& d) { return d.service(mdp::wire::service_closing) && d.words.size() > 1; }) == want);
    const auto ids = refused();
    CHECK(!ids.empty() && *ids.begin() == 2 && *ids.rbegin() == 1001);

    r.send(raw::confirmation(1001, {}, a.incarnation()).cspan()); // the watermark passes everything
    std::vector<mdp::received_message> out;
    CHECK(wait_for([&] {
        a.receive(out, 16, 20ms);
        return !out.empty();
    }));
    stopper.join();
    CHECK(stopped);
    CHECK_EQ(out.size(), 1u);
    CHECK_EQ(a.stats_snapshot().counters.messages_refused_closing, 1000u);
}

// ---- 2. the hold of a packet filter ----------------------------------------------------------------

// max_rx_held_datagrams=2, a filter that delays everything received, 5 datagrams: 2 are held and handled when
// they are due, 3 are dropped.
void held_by_a_filter()
{
    mdp::config c = quiet_config("max_rx_held_datagrams=2");
    c.filter = [](mdp::filter_direction d, const mdp::endpoint&, std::span<const std::byte>) {
        mdp::filter_verdict v;
        if (d == mdp::filter_direction::rx) {
            v.delay = 2s;
        }
        return v;
    };
    mdp::context a(c);
    raw::socket_to r(a.local_endpoint());
    a.start();
    const auto junk = raw::filled(8, 0);
    for (int i = 0; i < 5; i++) {
        r.send(junk.cspan());
    }
    CHECK(wait_for([&] {
        const auto s = a.stats_snapshot().counters;
        return s.filter_delayed + s.filter_rx_dropped == 5;
    }));
    CHECK_EQ(a.stats_snapshot().counters.filter_delayed, 2u);
    CHECK_EQ(a.stats_snapshot().counters.filter_rx_dropped, 3u);
    CHECK(wait_for([&] { return a.stats_snapshot().counters.rx_packets == 2; }));
    a.stop();
}

// ---- 3. the same answer at every size --------------------------------------------------------------

struct at
{
    const char* keys;
    unsigned receive_slots = 1024; // what every recvmmsg() call is given
    unsigned send_slots = 1024;    // what no sendmmsg() call exceeds
    uint32_t retries = 80;
};

// A delivered entry is repeated 8 times: with 16 doublings the last repeats lie seconds apart. Without
// doubling every wait is the timeout of 10 ms: more retransmissions, so that a slow run (a sanitizer build, one
// datagram a round) does not use them up.
constexpr const char* all_smallest = "receive_slots=1\nsend_slots=1\nmax_data_datagrams_per_peer=1\nblock_share_percent=1\n"
                                     "max_confirmation_datagrams_per_peer=1\nmax_closing_datagrams_per_peer=1\n"
                                     "max_rx_held_datagrams=1\nmax_backoff_doublings=0";
constexpr const char* all_largest =
    "receive_slots=65536\nsend_slots=65536\nmax_data_datagrams_per_peer=65536\nblock_share_percent=100\n"
    "max_confirmation_datagrams_per_peer=65536\nmax_closing_datagrams_per_peer=65536\n"
    "max_rx_held_datagrams=16777216\nmax_backoff_doublings=16";

constexpr std::array values{
    at{ .keys = "receive_slots=1", .receive_slots = 1 },
    at{ .keys = "receive_slots=64", .receive_slots = 64 },
    at{ .keys = "receive_slots=65536", .receive_slots = 65536 },
    at{ .keys = "send_slots=1", .send_slots = 1 },
    at{ .keys = "send_slots=64", .send_slots = 64 },
    at{ .keys = "send_slots=65536", .send_slots = 65536 },
    at{ .keys = "max_data_datagrams_per_peer=1" },
    at{ .keys = "max_data_datagrams_per_peer=256" },
    at{ .keys = "max_data_datagrams_per_peer=65536" },
    at{ .keys = "block_share_percent=1" },
    at{ .keys = "block_share_percent=50" },
    at{ .keys = "block_share_percent=100" },
    at{ .keys = "max_confirmation_datagrams_per_peer=1" },
    at{ .keys = "max_confirmation_datagrams_per_peer=256" },
    at{ .keys = "max_confirmation_datagrams_per_peer=65536" },
    at{ .keys = "max_closing_datagrams_per_peer=1" },
    at{ .keys = "max_closing_datagrams_per_peer=64" },
    at{ .keys = "max_closing_datagrams_per_peer=65536" },
    at{ .keys = "max_rx_held_datagrams=1" },
    at{ .keys = "max_rx_held_datagrams=64" },
    at{ .keys = "max_rx_held_datagrams=16777216" },
    at{ .keys = "max_backoff_doublings=0", .retries = 2000 },
    at{ .keys = "max_backoff_doublings=3" },
    at{ .keys = "max_backoff_doublings=16" },
    at{ .keys = all_smallest, .receive_slots = 1, .send_slots = 1, .retries = 2000 },
    at{ .keys = all_largest, .receive_slots = 65536, .send_slots = 65536 },
};

void same_answer_at_every_value()
{
    uint64_t seed = 200;
    for (const at& v : values) {
        lossy::test_case c;
        c.name = v.keys == all_smallest ? "all smallest" : v.keys == all_largest ? "all largest" : v.keys;
        c.config = v.keys;
        c.messages = 200;
        c.max_size = 5000; // some of one datagram, some of several blocks
        c.loss = 0.08;
        c.duplicate = 0.08;
        c.reorder = 0.15;
        c.seed = seed++;
        c.retry_limit = v.retries;
        calls.reset_extremes();
        const auto o = lossy::run(c);
        std::printf("%s%s\n", o.ok ? "" : "FAILED ", o.summary.c_str());
        std::fflush(stdout);
        const unsigned vlen = receive_vlen(v.receive_slots, mdp::config{}.receive_coalescing);
        CHECK_EQ(calls.least_recv_slots.load(), vlen);
        CHECK_EQ(calls.most_recv_slots.load(), vlen);
        CHECK(calls.most_send_batch.load() <= v.send_slots);
    }
}

} // namespace

int main()
{
    for (const bool coalescing : { false, true }) {
        receive_calls(1, coalescing);
        receive_calls(64, coalescing);
        receive_calls(65536, coalescing);
    }
    rounds_of_the_sender();
    confirmations_of_a_round(1, { 1, 1, 1, 1, 1, 1, 1, 1 });
    confirmations_of_a_round(32, { 8 });
    confirmations_of_a_round(65536, { 8 });
    notices_of_a_round(1, { 1, 1, 1, 1, 1, 1, 1, 1 });
    notices_of_a_round(4, { 4, 4 });
    notices_of_a_round(65536, { 8 });
    held_by_a_filter();
    same_answer_at_every_value();
    return CHECK_RESULT();
}
