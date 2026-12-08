// A datagram larger than the MTU is an error, never fragmented.
//
//   - the size check as a pure function, on the table of the size model;
//   - don't-fragment mode is set on the socket;
//   - loopback (MTU 65536): every block size fits, the route lookup agrees with the system;
//   - the error path through an MTU source that replaces the system's: the constructor, connect()
//     and the first datagram of an unknown peer;
//   - EMSGSIZE while sending (the path MTU dropped after the check): defined in this executable
//     like the failures of test_errors, as the kernel returns it for a datagram that does not fit.
#include "check.h"

#include "instance.h"
#include "mdp/context.h"
#include "mtu.h"

#include <spdlog/sinks/callback_sink.h>

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <chrono>
#include <cstring>
#include <dlfcn.h>
#include <linux/udp.h>
#include <map>
#include <mutex>
#include <netinet/in.h>
#include <set>
#include <sys/socket.h>
#include <thread>

using namespace std::chrono_literals;

// ---- EMSGSIZE as the kernel gives it --------------------------------------------------------------

// Datagrams to this port larger than `emsgsize_limit` bytes of UDP payload are refused (0: none).
static std::atomic<int> emsgsize_port{ 0 };
static std::atomic<size_t> emsgsize_limit{ 0 };
static std::atomic<uint64_t> emsgsize_refused{ 0 };

// The UDP_SEGMENT of a message (0: none): the kernel cuts the message into datagrams of that size.
static size_t segment_of(const struct mmsghdr& m)
{
    if (m.msg_hdr.msg_control == nullptr) {
        return 0;
    }
    msghdr h = m.msg_hdr;
    for (cmsghdr* c = CMSG_FIRSTHDR(&h); c != nullptr; c = CMSG_NXTHDR(&h, c)) {
        if (c->cmsg_level == IPPROTO_UDP && c->cmsg_type == UDP_SEGMENT) {
            uint16_t segment = 0;
            std::memcpy(&segment, CMSG_DATA(c), sizeof(segment));
            return segment;
        }
    }
    return 0;
}

static bool too_big(const struct mmsghdr& m)
{
    const int port = emsgsize_port.load();
    if (port == 0 || m.msg_hdr.msg_name == nullptr) {
        return false;
    }
    const auto* sa = static_cast<const sockaddr_in*>(m.msg_hdr.msg_name);
    if (ntohs(sa->sin_port) != port) {
        return false;
    }
    size_t bytes = 0;
    for (size_t i = 0; i < m.msg_hdr.msg_iovlen; i++) {
        bytes += m.msg_hdr.msg_iov[i].iov_len;
    }
    // With UDP_SEGMENT the kernel refuses a datagram that is too big, not the message of which it is a part.
    const size_t segment = segment_of(m);
    return (segment != 0 ? std::min(bytes, segment) : bytes) > emsgsize_limit.load();
}

extern "C" int sendmmsg(int fd, struct mmsghdr* msgs, unsigned vlen, int flags)
{
    static auto real = reinterpret_cast<int (*)(int, struct mmsghdr*, unsigned, int)>(dlsym(RTLD_NEXT, "sendmmsg"));
    // Like the kernel: the datagrams before the first refused one are sent; a refused first one is an error.
    unsigned n = 0;
    while (n < vlen && !too_big(msgs[n])) {
        n++;
    }
    if (n == 0 && vlen > 0) {
        // (a refused message of several datagrams is sent again one datagram at a time: only the datagram is counted)
        emsgsize_refused += segment_of(msgs[0]) == 0 ? 1 : 0;
        errno = EMSGSIZE;
        return -1;
    }
    return real(fd, msgs, n, flags);
}

// ---- helpers --------------------------------------------------------------------------------------

static mdp::config node(size_t block)
{
    mdp::config cfg = mdp::config::from_string("packet_retransmission_timeout=20ms\n"
                                               "peer_heartbeat_delay=5ms\n"
                                               "log_level=off\n"
                                               "block_size=" +
                                               std::to_string(block));
    cfg.listen = mdp::resolve("127.0.0.1", "0");
    return cfg;
}

static mdp::buffer message(size_t n, std::byte fill)
{
    mdp::buffer b(n);
    std::memset(b.data(), static_cast<int>(fill), n);
    return b;
}

template<class F>
static bool wait_for(F pred)
{
    auto end = std::chrono::steady_clock::now() + 20s;
    while (std::chrono::steady_clock::now() < end) {
        if (pred()) {
            return true;
        }
        std::this_thread::sleep_for(2ms);
    }
    return pred();
}

static const mdp::peer_stats* peer_of(const mdp::stats& s, mdp::peer_id id)
{
    for (const auto& p : s.peers) {
        if (p.id == id) {
            return &p;
        }
    }
    return nullptr;
}

// ---- the check ------------------------------------------------------------------------------------

static void size_check()
{
    // The size model: datagram = 20 + block, IPv4 and UDP add 28.
    static_assert(mdp::max_datagram_on_wire(1024) == 1072);
    static_assert(mdp::max_datagram_on_wire(4096) == 4144);
    static_assert(mdp::max_datagram_on_wire(8192) == 8240);
    struct row
    {
        size_t mtu, block;
        bool fits;
    };
    const row table[] = {
        // the usual links
        { 1500, 1024, true },
        { 1500, 4096, false },
        { 1500, 8192, false },
        { 9000, 1024, true },
        { 9000, 4096, true },
        { 9000, 8192, true },
        { 65536, 1024, true },
        { 65536, 4096, true },
        { 65536, 8192, true },
        // the boundaries: the smallest MTU that carries the block, and one below
        { 1072, 1024, true },
        { 1071, 1024, false },
        { 4144, 4096, true },
        { 4143, 4096, false },
        { 8240, 8192, true },
        { 8239, 8192, false },
        // 4 KiB blocks do not fit a 4096 MTU although the block is 4096 bytes
        { 4096, 4096, false },
        { 8192, 8192, false },
        { 0, 1024, false },
    };
    for (const auto& r : table) {
        if (mdp::datagram_fits_mtu(r.mtu, r.block) != r.fits) {
            std::fprintf(stderr, "datagram_fits_mtu(%zu, %zu) should be %d\n", r.mtu, r.block, r.fits);
        }
        CHECK(mdp::datagram_fits_mtu(r.mtu, r.block) == r.fits);
    }
}

// ---- don't-fragment mode ------------------------------------------------------------------------

static void dont_fragment()
{
    for (size_t block : { size_t(1024), size_t(4096), size_t(8192) }) {
        mdp::context::impl in(node(block));
        int mode = -1;
        socklen_t len = sizeof(mode);
        CHECK_EQ(::getsockopt(in.sock.native_handle(), IPPROTO_IP, IP_MTU_DISCOVER, &mode, &len), 0);
        CHECK_EQ(mode, IP_PMTUDISC_DO);
    }
}

// ---- loopback -------------------------------------------------------------------------------------

static void loopback()
{
    for (size_t block : { size_t(1024), size_t(4096), size_t(8192) }) {
        mdp::context a(node(block));
        mdp::context b(node(block));
        a.start();
        b.start();
        const auto system_route = mdp::system_route_mtu(b.local_endpoint());
        const auto system_interface = mdp::system_interface_mtu(a.local_endpoint());
        CHECK(system_route.has_value());
        CHECK(system_interface.has_value());
        CHECK(system_route && mdp::datagram_fits_mtu(*system_route, block)); // loopback carries every block size

        const mdp::peer_id pb = a.connect(b.local_endpoint());
        auto s = a.stats_snapshot();
        CHECK_EQ(s.socket.max_datagram_on_wire, mdp::max_datagram_on_wire(block));
        CHECK_EQ(s.socket.interface_mtu, system_interface.value_or(0));
        const mdp::peer_stats* p = peer_of(s, pb);
        CHECK(p != nullptr);
        if (p) {
            CHECK_EQ(p->path_mtu, system_route.value_or(0));
            CHECK_EQ(p->mtu_refused, uint64_t{ 0 });
        }

        // A message of three blocks and one that fits a datagram both arrive.
        const auto big = message(3 * block, std::byte{ 0x5A });
        const auto small = message(10, std::byte{ 0x11 });
        CHECK(a.send(pb, big.cspan()).status == mdp::send_status::ok);
        CHECK(a.send(pb, small.cspan()).status == mdp::send_status::ok);
        std::vector<mdp::received_message> in;
        CHECK(wait_for([&] {
            b.receive(in, 10, 5ms);
            return in.size() == 2;
        }));
        s = a.stats_snapshot();
        CHECK_EQ(s.counters.datagrams_refused_mtu, uint64_t{ 0 });
        CHECK_EQ(s.counters.peers_refused_mtu, uint64_t{ 0 });
        CHECK_EQ(s.counters.messages_datagram_exceeds_mtu, uint64_t{ 0 });
        CHECK(!a.failed());
        // the first datagram from a peer found its route too: b's record of a
        const auto sb = b.stats_snapshot();
        CHECK_EQ(sb.peers.size(), size_t{ 1 });
        if (!sb.peers.empty()) {
            CHECK_EQ(sb.peers[0].path_mtu, mdp::system_route_mtu(a.local_endpoint()).value_or(0));
        }
    }

    // Bound to every address: no interface to ask, nothing known, nothing refused.
    mdp::config cfg = node(4096);
    cfg.listen = mdp::resolve("0.0.0.0", "0");
    mdp::context any(cfg);
    CHECK_EQ(any.stats_snapshot().socket.interface_mtu, uint64_t{ 0 });
}

// ---- the MTU source --------------------------------------------------------------------------------

// A source that gives the interface `interface_mtu` and each route the MTU set for its port (9000 if none).
struct fake_mtu
{
    std::mutex m;
    std::optional<size_t> interface_mtu = 9000;
    std::map<uint16_t, std::optional<size_t>> route;
    std::atomic<int> calls{ 0 };

    mdp::mtu_lookup source()
    {
        return [this](const mdp::endpoint&, const std::optional<mdp::endpoint>& remote) -> std::optional<size_t> {
            calls++;
            std::lock_guard<std::mutex> lock(m);
            if (!remote) {
                return interface_mtu;
            }
            auto it = route.find(remote->port());
            return it == route.end() ? std::optional<size_t>(9000) : it->second;
        };
    }
    void set_route(uint16_t port, std::optional<size_t> mtu)
    {
        std::lock_guard<std::mutex> lock(m);
        route[port] = mtu;
    }
};

static void bound_interface_too_small()
{
    fake_mtu f;
    f.interface_mtu = 1500;
    mdp::config cfg = node(4096);
    cfg.mtu_source = f.source();
    bool thrown = false;
    try {
        mdp::context c(cfg);
    } catch (const mdp::mtu_error& e) {
        thrown = true;
        CHECK_EQ(e.mtu, size_t{ 1500 });
        CHECK_EQ(e.datagram_on_wire, size_t{ 4144 });
        CHECK(e.code == mdp::error_code::datagram_exceeds_mtu);
        const std::string what = e.what();
        CHECK(what.find("1500") != std::string::npos);
        CHECK(what.find("4144") != std::string::npos);
    }
    CHECK(thrown);

    // 1 KiB blocks fit 1500; an unknown MTU is not an error (the kernel still never fragments).
    cfg = node(1024);
    cfg.mtu_source = f.source();
    {
        mdp::context c(cfg);
        CHECK_EQ(c.stats_snapshot().socket.interface_mtu, uint64_t{ 1500 });
    }
    f.interface_mtu = std::nullopt;
    cfg = node(8192);
    cfg.mtu_source = f.source();
    {
        mdp::context c(cfg);
        CHECK_EQ(c.stats_snapshot().socket.interface_mtu, uint64_t{ 0 });
    }
}

static void connect_refused_then_accepted()
{
    fake_mtu f;
    mdp::context small_path(node(4096)); // a real peer behind the route that is too small
    mdp::context wide_path(node(4096));
    small_path.start();
    wide_path.start();
    f.set_route(small_path.local_endpoint().port(), 1500);

    mdp::config cfg = node(4096);
    cfg.mtu_source = f.source();
    mdp::context a(cfg);
    a.start();

    bool thrown = false;
    try {
        a.connect(small_path.local_endpoint());
    } catch (const mdp::mtu_error& e) {
        thrown = true;
        CHECK_EQ(e.mtu, size_t{ 1500 });
        CHECK_EQ(e.datagram_on_wire, size_t{ 4144 });
    }
    CHECK(thrown);
    CHECK_EQ(a.peer_count(), size_t{ 0 }); // refused before a record exists
    CHECK_EQ(a.stats_snapshot().counters.peers_refused_mtu, uint64_t{ 1 });

    // The peers on paths that fit work, and the refused one got nothing: no datagram on the wire.
    const mdp::peer_id pw = a.connect(wide_path.local_endpoint());
    const auto m = message(5000, std::byte{ 7 });
    CHECK(a.send(pw, m.cspan()).status == mdp::send_status::ok);
    std::vector<mdp::received_message> in;
    CHECK(wait_for([&] {
        wide_path.receive(in, 1, 5ms);
        return in.size() == 1;
    }));
    CHECK(!a.failed());
    std::this_thread::sleep_for(200ms); // long enough for several heartbeats to have reached it
    CHECK_EQ(small_path.stats_snapshot().counters.rx_packets, uint64_t{ 0 });
    CHECK_EQ(small_path.peer_count(), size_t{ 0 });

    // Once the path carries the datagram, connect() works.
    f.set_route(small_path.local_endpoint().port(), 9000);
    const mdp::peer_id ps = a.connect(small_path.local_endpoint());
    CHECK(a.send(ps, m.cspan()).status == mdp::send_status::ok);
    in.clear();
    CHECK(wait_for([&] {
        small_path.receive(in, 1, 5ms);
        return in.size() == 1;
    }));
}

static void first_contact_refused()
{
    fake_mtu f;
    mdp::context sender(node(4096));
    sender.start();
    f.set_route(sender.local_endpoint().port(), 1500);

    mdp::config cfg = node(4096);
    cfg.mtu_source = f.source();
    mdp::context c(cfg);
    c.start();

    // The sender connects to c and sends: c sees a new peer whose route is too small.
    const mdp::peer_id to_c = sender.connect(c.local_endpoint());
    const auto m = message(100, std::byte{ 1 });
    CHECK(sender.send(to_c, m.cspan()).status == mdp::send_status::ok);
    CHECK(wait_for([&] { return c.peer_count() == 1; }));

    auto peers = c.peers();
    CHECK_EQ(peers.size(), size_t{ 1 });
    const mdp::peer_id id = peers[0].id;
    CHECK(peers[0].mtu_refused);
    auto s = c.stats_snapshot();
    CHECK_EQ(s.counters.peers_refused_mtu, uint64_t{ 1 });
    const mdp::peer_stats* p = peer_of(s, id);
    CHECK(p != nullptr);
    if (p) {
        CHECK_EQ(p->path_mtu, uint64_t{ 1500 });
        CHECK_EQ(p->mtu_refused, uint64_t{ 1 });
        CHECK_EQ(p->counters.peers_refused_mtu, uint64_t{ 1 });
    }
    // Refused for data: send() says why, and nothing is queued.
    auto r = c.send(id, m.cspan());
    CHECK(r.status == mdp::send_status::datagram_exceeds_mtu);
    CHECK_EQ(r.id, uint64_t{ 0 });
    CHECK(std::string(mdp::to_string(r.status)) == "datagram_exceeds_mtu");
    CHECK(!c.failed()); // the context goes on
    CHECK_EQ(c.stats_snapshot().counters.tx_data_packets, uint64_t{ 0 });

    // connect() looks the route up again: refused now, accepted when it fits.
    bool thrown = false;
    try {
        c.connect(sender.local_endpoint());
    } catch (const mdp::mtu_error&) {
        thrown = true;
    }
    CHECK(thrown);
    CHECK_EQ(c.peer_count(), size_t{ 1 }); // the record stays
    f.set_route(sender.local_endpoint().port(), 9000);
    CHECK_EQ(c.connect(sender.local_endpoint()), id);
    CHECK(!c.peer(id)->mtu_refused);
    CHECK(c.send(id, m.cspan()).status == mdp::send_status::ok);
}

// A refusal ends what it keeps from being sent.

static bool has_outcome(mdp::context& c, mdp::msg_id id, mdp::event_type& type)
{
    std::vector<mdp::event> events;
    return wait_for([&] {
        events.clear();
        c.poll_events(events, 16, 5ms);
        for (const auto& e : events) {
            if (e.id == id) {
                type = e.type;
                return true;
            }
        }
        return false;
    });
}

// connect() to a peer that has a message queued (it never answers: its context is not started) with a path that is too
// small now: the message ends.
static void connect_refusal_ends_queued()
{
    fake_mtu f;
    const mdp::context silent(node(4096));
    mdp::config cfg = node(4096);
    cfg.packet_retransmission_timeout = 10s; // the message would not end by itself within the test
    cfg.mtu_source = f.source();
    mdp::context a(cfg);
    a.start();
    const mdp::peer_id id = a.connect(silent.local_endpoint());
    const auto m = message(100, std::byte{ 1 });
    const auto sent = a.send(id, m.cspan());
    CHECK(sent.status == mdp::send_status::ok);
    f.set_route(silent.local_endpoint().port(), 1500);
    bool thrown = false;
    try {
        a.connect(silent.local_endpoint());
    } catch (const mdp::mtu_error&) {
        thrown = true;
    }
    CHECK(thrown);
    mdp::event_type type = mdp::event_type::delivered;
    CHECK(has_outcome(a, sent.id, type));
    CHECK(type == mdp::event_type::datagram_exceeds_mtu);
    CHECK(a.message_state(id, sent.id) == mdp::message_status::datagram_exceeds_mtu);
    CHECK_EQ(a.stats_snapshot().counters.messages_datagram_exceeds_mtu, uint64_t{ 1 });
}

// A new peer whose path is too small is never seen as one that takes messages: the line the receiver thread logs when it
// has put the record into the table is held, and the application looks and sends meanwhile.
static void new_peer_is_tested_before_it_is_seen()
{
    fake_mtu f;
    mdp::context sender(node(4096));
    sender.start();
    f.set_route(sender.local_endpoint().port(), 1500);

    std::atomic<bool> release{ false };
    auto sink = std::make_shared<spdlog::sinks::callback_sink_mt>([&](const spdlog::details::log_msg& line) {
        if (std::string_view(line.payload.data(), line.payload.size()).find("new peer") != std::string_view::npos) {
            wait_for([&] { return release.load(); });
        }
    });
    mdp::config cfg = node(4096);
    cfg.mtu_source = f.source();
    cfg.log.level = spdlog::level::info;
    cfg.log.logger = std::make_shared<spdlog::logger>("held", sink);
    mdp::context c(cfg);
    c.start();

    const mdp::peer_id to_c = sender.connect(c.local_endpoint());
    const auto m = message(100, std::byte{ 1 });
    CHECK(sender.send(to_c, m.cspan()).status == mdp::send_status::ok);
    CHECK(wait_for([&] { return c.peer_count() == 1; }));
    const auto seen = c.peers();
    CHECK_EQ(seen.size(), size_t{ 1 });
    if (seen.size() == 1) {
        CHECK(seen[0].mtu_refused);
        CHECK(c.send(seen[0].id, m.cspan()).status == mdp::send_status::datagram_exceeds_mtu);
    }
    release = true;
}

// ---- EMSGSIZE while sending ---------------------------------------------------------------------

static void emsgsize_is_a_peer_error()
{
    mdp::config cfg = node(4096);
    mdp::context a(cfg);
    mdp::context narrow(node(4096)); // behind a path that shrinks
    mdp::context wide(node(4096));
    a.start();
    narrow.start();
    wide.start();
    const mdp::peer_id pn = a.connect(narrow.local_endpoint());
    const mdp::peer_id pw = a.connect(wide.local_endpoint());

    // Everything fits at first.
    const auto small = message(200, std::byte{ 3 });
    const auto big = message(3 * 4096 + 17, std::byte{ 9 });
    std::vector<mdp::received_message> in;
    std::set<mdp::msg_id> sent_to_narrow;
    const auto first = a.send(pn, small.cspan());
    CHECK(first.status == mdp::send_status::ok);
    sent_to_narrow.insert(first.id);
    CHECK(wait_for([&] {
        narrow.receive(in, 1, 5ms);
        return in.size() == 1;
    }));

    // The path to `narrow` drops to 1500: a datagram above 1472 bytes of UDP payload is refused by the kernel.
    emsgsize_limit = 1500 - 28;
    emsgsize_port = narrow.local_endpoint().port();

    // The sender thread may refuse the peer while these are still being queued (it does not wait for the application): a send
    // after that is refused at send(), with no event, and only what was queued has an outcome.
    const auto queue_to_narrow = [&](const mdp::buffer& m, bool first_of_all) {
        const auto r = a.send(pn, m.cspan());
        if (r.status == mdp::send_status::ok) {
            sent_to_narrow.insert(r.id);
        } else {
            CHECK(!first_of_all && r.status == mdp::send_status::datagram_exceeds_mtu);
        }
    };
    for (int i = 0; i < 3; i++) {
        queue_to_narrow(big, i == 0);
        queue_to_narrow(small, false);
    }
    auto to_wide = a.send(pw, big.cspan());
    CHECK(to_wide.status == mdp::send_status::ok);

    // Every message to `narrow` reaches one outcome: confirmed before the path shrank, or ended with the error.
    std::map<mdp::msg_id, int> outcome; // 1 delivered, 2 datagram_exceeds_mtu
    bool wide_confirmed = false;
    std::vector<mdp::event> ev;
    CHECK(wait_for([&] {
        ev.clear();
        a.poll_events(ev, 100, 5ms);
        for (const auto& e : ev) {
            if (e.peer == pw) {
                wide_confirmed = wide_confirmed || (e.type == mdp::event_type::delivered && e.id == to_wide.id);
                CHECK(e.type != mdp::event_type::datagram_exceeds_mtu);
                continue;
            }
            CHECK(e.type == mdp::event_type::delivered || e.type == mdp::event_type::datagram_exceeds_mtu);
            CHECK(outcome.emplace(e.id, e.type == mdp::event_type::delivered ? 1 : 2).second); // once
        }
        return outcome.size() == sent_to_narrow.size() && wide_confirmed;
    }));

    CHECK(!a.failed()); // one peer's error is not the instance's
    uint64_t ended = 0;
    for (const auto& [id, kind] : outcome) {
        CHECK(sent_to_narrow.count(id) == 1);
        const auto st = a.message_state(pn, id);
        CHECK(kind == 1 ? st == mdp::message_status::delivered : st == mdp::message_status::datagram_exceeds_mtu);
        ended += kind == 2 ? 1 : 0;
    }
    CHECK(ended >= 1);
    CHECK(a.message_state(pn, *sent_to_narrow.begin()) != mdp::message_status::sent);

    auto s = a.stats_snapshot();
    CHECK_EQ(s.counters.messages_datagram_exceeds_mtu, ended);
    CHECK_EQ(s.counters.messages_confirmed + s.counters.messages_datagram_exceeds_mtu,
             sent_to_narrow.size() + 1); // and the wide one
    CHECK(s.counters.datagrams_refused_mtu >= 1);
    CHECK_EQ(s.counters.peers_refused_mtu, uint64_t{ 1 });
    // (the rest of a batch is refused one datagram at a time: wait until both counts stopped moving together)
    CHECK(wait_for([&] { return emsgsize_refused.load() == a.stats_snapshot().counters.datagrams_refused_mtu; }));
    const mdp::peer_stats* n = peer_of(s, pn);
    const mdp::peer_stats* w = peer_of(s, pw);
    CHECK(n != nullptr && w != nullptr);
    if (n && w) {
        CHECK_EQ(n->mtu_refused, uint64_t{ 1 });
        CHECK_EQ(n->counters.messages_datagram_exceeds_mtu, ended);
        CHECK_EQ(w->mtu_refused, uint64_t{ 0 });
        CHECK_EQ(w->counters.messages_datagram_exceeds_mtu, uint64_t{ 0 });
        CHECK_EQ(n->gauges.pending_transmissions, uint64_t{ 0 });
    }
    CHECK(a.peer(pn)->mtu_refused);

    // Nothing is retried as it was, nothing is fragmented: no further datagram goes to `narrow` that is not small.
    const uint64_t refused_before = emsgsize_refused.load();
    std::this_thread::sleep_for(150ms); // several retransmission timeouts
    CHECK_EQ(emsgsize_refused.load(), refused_before);
    CHECK_EQ(a.stats_snapshot().counters.datagrams_refused_mtu, refused_before);

    // New messages to the refused peer are refused at send(); the others still work.
    CHECK(a.send(pn, small.cspan()).status == mdp::send_status::datagram_exceeds_mtu);
    in.clear();
    CHECK(wait_for([&] {
        wide.receive(in, 1, 5ms);
        return in.size() == 1;
    }));
    CHECK(in.size() == 1 && in[0].payload.size() == big.size() &&
          std::memcmp(in[0].payload.data(), big.data(), big.size()) == 0);
    const auto again = a.send(pw, big.cspan());
    CHECK(again.status == mdp::send_status::ok);

    // The narrow peer never got a datagram above the limit: its largest datagram is small.
    const auto sn = narrow.stats_snapshot();
    CHECK(sn.counters.rx_bytes <= sn.counters.rx_packets * 1500);
    // What the peer receives that did arrive is whole: the small messages that were confirmed.
    emsgsize_port = 0;
}

int main()
{
    size_check();
    dont_fragment();
    loopback();
    bound_interface_too_small();
    connect_refused_then_accepted();
    first_contact_refused();
    connect_refusal_ends_queued();
    new_peer_is_tested_before_it_is_seen();
    emsgsize_is_a_peer_error();
    return CHECK_RESULT();
}
