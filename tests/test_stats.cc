// Counters: each event is counted exactly once, and the counters of two
// instances agree up to what the network lost.
//
// The host loopback may drop datagrams (a netem qdisc has been observed on
// lo), so:
//  - injected datagrams are sent again until the receiving instance has
//    counted one more datagram; the count, not the send, is what is checked;
//  - properties that tie two instances together are inequalities with a
//    tolerance far above the loss rate, or identities that hold per instance
//    (read after stop(), when the counters no longer move).
#include "check.h"

#include "load_generator.h"
#include "mdp/context.h"

#include <arpa/inet.h>
#include <atomic>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <netinet/in.h>
#include <string>
#include <sys/socket.h>
#include <thread>
#include <unistd.h>
#include <vector>

using namespace std::chrono_literals;

static mdp::config loopback_config()
{
    mdp::config cfg;
    cfg.listen = mdp::resolve("127.0.0.1", "0");
    return cfg;
}

template<class F>
static bool wait_for(F pred, std::chrono::milliseconds limit = 10s)
{
    auto end = std::chrono::steady_clock::now() + limit;
    while (std::chrono::steady_clock::now() < end) {
        if (pred()) {
            return true;
        }
        std::this_thread::sleep_for(5ms);
    }
    return pred();
}

// ---- datagrams of the wire format (host byte order, 20-byte header) --------

static std::vector<uint8_t> packet(uint8_t flags, uint64_t id, uint32_t size_field, const std::vector<uint8_t>& payload)
{
    std::vector<uint8_t> p(20 + payload.size());
    uint64_t fid = (static_cast<uint64_t>(flags) << 56) | id;
    uint32_t block = 0, crc = 0xCCCCCCCC;
    memcpy(&p[0], &fid, 8);
    memcpy(&p[8], &size_field, 4);
    memcpy(&p[12], &block, 4);
    memcpy(&p[16], &crc, 4);
    if (!payload.empty()) {
        memcpy(&p[20], payload.data(), payload.size());
    }
    return p;
}

static std::vector<uint8_t> words(std::initializer_list<uint64_t> w)
{
    std::vector<uint8_t> v(w.size() * 8);
    size_t i = 0;
    for (uint64_t x : w) {
        memcpy(&v[i], &x, 8);
        i += 8;
    }
    return v;
}

constexpr uint8_t SERVICE = 0x80, DELIVERED = 0x40, CONFIRMATION = 0x01;
constexpr uint64_t DELIVERED_BIT = static_cast<uint64_t>(DELIVERED) << 56;

struct raw_socket
{
    int fd;
    explicit raw_socket(const mdp::endpoint& dst) : dst_(dst)
    {
        fd = socket(AF_INET, SOCK_DGRAM, 0);
        CHECK(fd >= 0);
        sockaddr_in a{};
        a.sin_family = AF_INET;
        a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        CHECK(bind(fd, reinterpret_cast<sockaddr*>(&a), sizeof(a)) == 0);
        socklen_t l = sizeof(a);
        getsockname(fd, reinterpret_cast<sockaddr*>(&a), &l);
        port = ntohs(a.sin_port);
    }
    ~raw_socket() { close(fd); }
    void send(const std::vector<uint8_t>& p)
    {
        sockaddr_in a{};
        a.sin_family = AF_INET;
        a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        a.sin_port = htons(dst_.port());
        sendto(fd, p.data(), p.size(), 0, reinterpret_cast<sockaddr*>(&a), sizeof(a));
    }
    int port;

private:
    mdp::endpoint dst_;
};

// Sends `p` until the instance has counted one more received datagram; returns
// the counters before and after (after a short settling time).
struct delta
{
    mdp::counters before, after;
    uint64_t operator()(uint64_t mdp::counters::* f) const { return after.*f - before.*f; }
};

static delta inject(mdp::context& c, raw_socket& r, const std::vector<uint8_t>& p)
{
    delta d;
    d.before = c.stats_snapshot().counters;
    bool seen = false;
    for (int attempt = 0; attempt < 100 && !seen; attempt++) {
        r.send(p);
        seen = wait_for([&] { return c.stats_snapshot().counters.rx_packets > d.before.rx_packets; }, 200ms);
    }
    CHECK(seen);
    std::this_thread::sleep_for(60ms); // the receiver thread finishes the datagram
    d.after = c.stats_snapshot().counters;
    return d;
}

static void scripted_sequence()
{
    mdp::context b(loopback_config());
    b.start();
    raw_socket r(b.local_endpoint());

    auto expect = [&](const delta& d,
                      const char* what,
                      uint64_t pk,
                      uint64_t bytes,
                      uint64_t mdp::counters::* cls,
                      uint64_t mdp::counters::* cls_bytes) {
        if (d(&mdp::counters::rx_packets) != 1 || d(&mdp::counters::rx_bytes) != bytes || d(cls) != 1 ||
            d(cls_bytes) != bytes) {
            fprintf(stderr, "step '%s' failed\n", what);
            CHECK(false);
        }
        (void)pk;
    };

    // 1. a data message of 100 bytes
    auto data1 = packet(0, 100, 100, std::vector<uint8_t>(100, 0xAB));
    auto d = inject(b, r, data1);
    expect(d, "data", 1, 120, &mdp::counters::rx_data_packets, &mdp::counters::rx_data_bytes);
    CHECK_EQ(d(&mdp::counters::messages_received), 1u);
    CHECK_EQ(d(&mdp::counters::rx_malformed_packets), 0u);
    CHECK_EQ(d(&mdp::counters::rx_other_packets), 0u);
    CHECK_EQ(d(&mdp::counters::duplicates_dropped), 0u);
    CHECK_EQ(b.peer_count(), 1u);
    {
        auto s = b.stats_snapshot();
        CHECK_EQ(s.peers.size(), 1u);
        CHECK_EQ(s.peers[0].address, "127.0.0.1:" + std::to_string(r.port));
        CHECK_EQ(s.peers[0].counters.rx_data_packets, 1u);
        CHECK_EQ(s.peers[0].counters.rx_packets, 1u);
        CHECK_EQ(s.peers[0].counters.messages_received, 1u);
    }

    // 2. the same datagram again: counted as received again (duplicates are
    // not detected yet, so none is counted as dropped)
    d = inject(b, r, data1);
    expect(d, "duplicate data", 1, 120, &mdp::counters::rx_data_packets, &mdp::counters::rx_data_bytes);
    CHECK_EQ(d(&mdp::counters::messages_received), 1u);
    CHECK_EQ(d(&mdp::counters::duplicates_dropped), 0u);

    // 3. a heartbeat carrying the watermark 7
    d = inject(b, r, packet(SERVICE | CONFIRMATION, 0, 8, words({ 7 })));
    expect(d, "heartbeat", 1, 28, &mdp::counters::rx_heartbeat_packets, &mdp::counters::rx_heartbeat_bytes);
    CHECK_EQ(b.stats_snapshot().peers[0].pccmid, 7u);

    // 4. a confirmation: watermark 5, entries 10 and 11 (flagged) and 12 (not)
    d = inject(b, r, packet(SERVICE | CONFIRMATION, 0, 32, words({ 5, DELIVERED_BIT | 10, DELIVERED_BIT | 11, 12 })));
    expect(d, "confirmation", 1, 52, &mdp::counters::rx_confirmation_packets, &mdp::counters::rx_confirmation_bytes);
    CHECK_EQ(d(&mdp::counters::messages_confirmed_received), 2u);
    {
        auto p = b.stats_snapshot().peers[0];
        CHECK_EQ(p.ccmid, 11u);
        CHECK_EQ(p.pccmid, 5u);
        CHECK_EQ(p.counters.messages_confirmed_received, 2u);
        CHECK_EQ(p.counters.rx_confirmation_packets, 1u);
    }

    // 5. a service datagram of a type the library does not know
    d = inject(b, r, packet(SERVICE | 0x02, 0, 0, {}));
    expect(d, "other", 1, 20, &mdp::counters::rx_other_packets, &mdp::counters::rx_other_bytes);

    // 6. malformed: shorter than the header
    d = inject(b, r, std::vector<uint8_t>{ 0x01 });
    expect(d, "short", 1, 1, &mdp::counters::rx_malformed_packets, &mdp::counters::rx_malformed_bytes);
    CHECK_EQ(d(&mdp::counters::malformed_short_header), 1u);
    CHECK_EQ(d(&mdp::counters::rx_data_packets), 0u);

    // malformed: a data message that declares 500 bytes and carries 50
    d = inject(b, r, packet(0, 101, 500, std::vector<uint8_t>(50, 1)));
    expect(d, "size", 1, 70, &mdp::counters::rx_malformed_packets, &mdp::counters::rx_malformed_bytes);
    CHECK_EQ(d(&mdp::counters::malformed_size_exceeds_datagram), 1u);
    CHECK_EQ(d(&mdp::counters::rx_data_packets), 0u);
    CHECK_EQ(d(&mdp::counters::messages_received), 0u);

    // malformed: a confirmation of 12 bytes (watermark 0 and 4 stray bytes)
    auto odd = words({ 0 });
    odd.resize(12, 0);
    d = inject(b, r, packet(SERVICE | CONFIRMATION, 0, 12, odd));
    expect(d, "confirmation size", 1, 32, &mdp::counters::rx_malformed_packets, &mdp::counters::rx_malformed_bytes);
    CHECK_EQ(d(&mdp::counters::malformed_confirmation_size), 1u);

    // The instance answers: confirmations of ids 1 and 2 reach the socket (and
    // are sent again, as the peer's watermark stays at 0).
    CHECK(wait_for([&] { return b.stats_snapshot().counters.retransmissions_confirmation > 0; }));

    b.stop();
    auto s = b.stats_snapshot();
    const auto& c = s.counters;

    // Totals and classes
    CHECK_EQ(c.rx_packets, 8u);
    CHECK_EQ(c.rx_data_packets, 2u);
    CHECK_EQ(c.rx_heartbeat_packets, 1u);
    CHECK_EQ(c.rx_confirmation_packets, 1u);
    CHECK_EQ(c.rx_other_packets, 1u);
    CHECK_EQ(c.rx_malformed_packets, 3u);
    CHECK_EQ(c.rx_bytes, 120u * 2 + 28 + 52 + 20 + 1 + 70 + 32);
    CHECK_EQ(c.rx_packets,
             c.rx_data_packets + c.rx_confirmation_packets + c.rx_heartbeat_packets + c.rx_other_packets +
                 c.rx_malformed_packets);
    CHECK_EQ(c.rx_bytes,
             c.rx_data_bytes + c.rx_confirmation_bytes + c.rx_heartbeat_bytes + c.rx_other_bytes + c.rx_malformed_bytes);
    CHECK_EQ(c.rx_malformed_packets,
             c.malformed_short_header + c.malformed_size_exceeds_datagram + c.malformed_confirmation_size);
    CHECK_EQ(c.malformed_flags, 0u);
    CHECK_EQ(c.malformed_checksum, 0u);
    CHECK_EQ(c.messages_received, 2u);

    // Counters of events that do not exist yet read 0; the received data
    // messages wait in the delivery queue (nobody called receive())
    CHECK_EQ(c.messages_delivered, 0u);
    CHECK_EQ(c.messages_confirmed_delivered, 0u);
    CHECK_EQ(c.messages_timed_out, 0u);
    CHECK_EQ(c.retransmissions_data, 0u);
    CHECK_EQ(c.duplicates_dropped, 0u);
    CHECK_EQ(c.reordered_seen, 0u);
    CHECK_EQ(s.gauges.pending_transmissions, 0u);
    CHECK_EQ(s.gauges.incomplete_messages, 0u);
    CHECK_EQ(s.gauges.delivery_queue_length, 2u);

    // Sent side: nothing but confirmations and heartbeats, exact after stop()
    CHECK_EQ(c.tx_data_packets, 0u);
    CHECK_EQ(c.messages_sent, 0u);
    CHECK_EQ(c.tx_packets, c.tx_confirmation_packets + c.tx_heartbeat_packets);
    CHECK_EQ(c.tx_bytes, c.tx_confirmation_bytes + c.tx_heartbeat_bytes);
    CHECK(c.tx_confirmation_packets >= 1);
    CHECK(c.retransmissions_confirmation >= 1);
    CHECK_EQ(s.io.sendmmsg_datagrams, c.tx_packets);
    CHECK_EQ(s.io.recvmmsg_datagrams, c.rx_packets);
    CHECK(s.io.sendmmsg_calls >= 1 && s.io.sendmmsg_calls <= s.io.sendmmsg_datagrams);
    CHECK(s.io.recvmmsg_calls >= 1 && s.io.recvmmsg_calls <= s.io.recvmmsg_datagrams);

    // Per peer: everything the sender did went to the one peer
    CHECK_EQ(s.peer_count, 1u);
    CHECK_EQ(s.peers[0].counters.tx_packets, c.tx_packets);
    CHECK_EQ(s.peers[0].counters.tx_confirmation_bytes, c.tx_confirmation_bytes);
    // (the unknown service type and the datagram shorter than a header, which
    // is dispatched on the previous header, reach no peer)
    CHECK_EQ(s.peers[0].counters.rx_packets, c.rx_packets - c.rx_other_packets - 1);
    CHECK_EQ(s.peers[0].counters.rx_malformed_packets, 2u);
    CHECK_EQ(s.peers[0].counters.retransmissions_confirmation, c.retransmissions_confirmation);
    // the two data messages and the malformed 'data' message were confirmed and wait for the watermark
    CHECK(s.gauges.pending_confirmations >= 1);
    CHECK_EQ(s.gauges.pending_confirmations, s.peers[0].gauges.pending_confirmations);
}

static void two_instances()
{
    constexpr uint64_t N = 2000;
    constexpr uint64_t DATAGRAM = 20 + 1024;

    mdp::context rx(loopback_config());
    mdp::config acfg = loopback_config();
    mdp::context tx(acfg);
    rx.start();
    tx.start();
    std::atomic<bool> never{ false };
    CHECK_EQ(generate_load(tx, tx.connect(rx.local_endpoint()), static_cast<int64_t>(N), 1024, never), static_cast<int64_t>(N));

    CHECK(wait_for([&] { return tx.stats_snapshot().counters.tx_data_packets >= N; }));
    CHECK(wait_for([&] { return rx.stats_snapshot().counters.rx_data_packets >= N * 9 / 10; }));
    // tx stops first: from then on rx receives nothing but what was in flight
    tx.stop();
    std::this_thread::sleep_for(300ms);
    rx.stop();

    auto t = tx.stats_snapshot();
    auto r = rx.stats_snapshot();

    // Sender: every message of the load was sent exactly once
    CHECK_EQ(t.counters.tx_data_packets, N);
    CHECK_EQ(t.counters.messages_sent, N);
    CHECK_EQ(t.counters.tx_data_bytes, N * DATAGRAM);
    CHECK_EQ(t.counters.tx_packets,
             t.counters.tx_data_packets + t.counters.tx_confirmation_packets + t.counters.tx_heartbeat_packets);
    CHECK_EQ(t.counters.tx_bytes, t.counters.tx_data_bytes + t.counters.tx_confirmation_bytes + t.counters.tx_heartbeat_bytes);
    CHECK_EQ(t.io.sendmmsg_datagrams, t.counters.tx_packets);

    // Receiver: identities that hold per instance
    CHECK_EQ(r.counters.rx_packets,
             r.counters.rx_data_packets + r.counters.rx_confirmation_packets + r.counters.rx_heartbeat_packets +
                 r.counters.rx_other_packets + r.counters.rx_malformed_packets);
    CHECK_EQ(r.counters.rx_bytes,
             r.counters.rx_data_bytes + r.counters.rx_confirmation_bytes + r.counters.rx_heartbeat_bytes +
                 r.counters.rx_other_bytes + r.counters.rx_malformed_bytes);
    CHECK_EQ(r.counters.rx_data_bytes, r.counters.rx_data_packets * DATAGRAM);
    CHECK_EQ(r.counters.messages_received, r.counters.rx_data_packets);
    CHECK_EQ(r.io.recvmmsg_datagrams, r.counters.rx_packets);
    CHECK_EQ(r.counters.rx_malformed_packets, 0u);
    CHECK_EQ(r.counters.rx_other_packets, 0u);
    CHECK_EQ(r.peers.size(), 1u);
    CHECK_EQ(r.counters.rx_packets, r.peers[0].counters.rx_packets);
    CHECK_EQ(r.counters.rx_data_packets, r.peers[0].counters.rx_data_packets);
    // everything the sender sent is attributed to a peer
    uint64_t attributed = 0;
    for (const auto& p : t.peers) {
        attributed += p.counters.tx_packets;
    }
    CHECK_EQ(t.counters.tx_packets, attributed);

    // Conservation between the two: tx sent everything rx received (the rx
    // side only hears from tx) and the difference is what the network lost.
    // The loopback loses about 1 %; 10 % plus a few packets is the tolerance.
    CHECK(r.counters.rx_packets <= t.counters.tx_packets);
    uint64_t lost = t.counters.tx_packets - r.counters.rx_packets;
    CHECK(lost <= t.counters.tx_packets / 10 + 3);
    CHECK(r.counters.rx_data_packets <= N);
    CHECK(r.counters.rx_data_packets >= N * 9 / 10);
    CHECK(t.counters.tx_bytes >= r.counters.rx_bytes);
    uint64_t lost_bytes = t.counters.tx_bytes - r.counters.rx_bytes;
    CHECK(lost_bytes >= lost * 28 && lost_bytes <= lost * DATAGRAM);

    // Gauges
    CHECK_EQ(t.peer_count, t.peers.size());
    CHECK_EQ(r.peer_count, 1u);
    CHECK_EQ(r.gauges.pending_confirmations, r.peers[0].gauges.pending_confirmations);
    // The receiver announces the sender's data ids as confirmed, the sender's
    // watermark (ccmid) is the highest id it learned from these confirmations.
    if (!t.peers.empty()) {
        CHECK(t.peers[0].ccmid <= N);
    }
}

// Writes a JSON document and a CSV time series of a live instance with a peer,
// then has python check them against docs/stats-schema.json.
static void output_files(const std::string& dir, const std::string& script, const std::string& schema)
{
    const std::string base = dir + "/stats-" + std::to_string(getpid());
    mdp::context b(loopback_config());
    b.start();
    raw_socket r(b.local_endpoint());
    inject(b, r, packet(0, 1, 10, std::vector<uint8_t>(10, 7)));

    std::ofstream csv(base + ".csv");
    mdp::stats_csv_writer w(csv);
    w.write(b.stats_snapshot());
    std::this_thread::sleep_for(50ms);
    w.write(b.stats_snapshot());
    csv.close();

    b.stop(); // the JSON checks identities between counters, exact only when nothing moves
    {
        std::ofstream js(base + ".json");
        js << mdp::stats_to_json(b.stats_snapshot()) << "\n";
    }

    std::string cmd = "python3 -I -m json.tool " + base + ".json > /dev/null && python3 -I " + script + " " + schema + " " +
                      base + ".json " + base + ".csv";
    CHECK_EQ(std::system(cmd.c_str()), 0);
    std::remove((base + ".json").c_str());
    std::remove((base + ".csv").c_str());
}

int main(int argc, char** argv)
{
    scripted_sequence();
    two_instances();
    if (argc == 4) {
        output_files(argv[1], argv[2], argv[3]);
    } else {
        fprintf(stderr, "usage: test_stats <output dir> <check script> <schema>\n");
        return 2;
    }
    return CHECK_RESULT();
}
