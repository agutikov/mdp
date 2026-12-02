// More than 1,000,000 unacknowledged confirmations for one peer: the instance
// reports confirmations_overflow to its owner (the process keeps running).
//
// A raw UDP socket plays a peer that sends distinct data messages and never
// acknowledges the confirmations it gets back.
#include "check.h"

#include "mdp/context.h"
#include "peer.h" // internal: unit test of the limit itself
#include "raw_packets.h"
#include "wire.h"

#include <atomic>
#include <chrono>
#include <cstring>
#include <sys/socket.h>
#include <thread>
#include <unistd.h>
#include <vector>

using namespace std::chrono_literals;

static void unit_limit()
{
    mdp_peer p;
    std::vector<uint64_t> batch;
    uint64_t id = 1;
    bool ok = true;
    while (ok && id < 1'100'000) {
        batch.clear();
        for (int i = 0; i < 1000; i++) {
            batch.push_back(id++);
        }
        ok = p.add_pending_confirmations(batch);
    }
    CHECK(!ok);
    CHECK(id > 1'000'000);
    CHECK(id <= 1'002'000);
}

int main()
{
    unit_limit();

    std::atomic<int> handler_calls{ 0 };
    mdp::config cfg;
    cfg.listen = mdp::resolve("127.0.0.1", "0");
    cfg.on_error = [&](const mdp::error& e) {
        CHECK(e.code == mdp::error_code::confirmations_overflow);
        handler_calls++;
    };
    mdp::context c(cfg);
    c.start();

    int fd = socket(AF_INET, SOCK_DGRAM, 0);
    CHECK(fd >= 0);
    auto dst = c.local_endpoint();

    // Data message: 20-byte header (flags_and_id, size, block, crc) and a 1-byte payload.
    constexpr int BATCH = 200;
    std::vector<mmsghdr> msgs(BATCH);
    std::vector<iovec> iov(2 * BATCH);
    std::byte payload{ 0 };
    mdp::buffer hdr(BATCH * mdp::wire::header_size);
    for (int i = 0; i < BATCH; i++) {
        iov[2 * i] = { hdr.data() + i * mdp::wire::header_size, mdp::wire::header_size };
        iov[2 * i + 1] = { &payload, 1 };
        memset(&msgs[i], 0, sizeof(mmsghdr));
        msgs[i].msg_hdr.msg_iov = &iov[2 * i];
        msgs[i].msg_hdr.msg_iovlen = 2;
        msgs[i].msg_hdr.msg_name = (void*)dst.data();
        msgs[i].msg_hdr.msg_namelen = dst.size();
    }

    uint64_t next_id = 1;
    uint64_t total = 0;
    auto deadline = std::chrono::steady_clock::now() + 280s;
    while (!c.failed() && std::chrono::steady_clock::now() < deadline) {
        for (int i = 0; i < BATCH; i++) {
            mdp::wire::header h;
            h.id = next_id++;
            h.size = 1;
            std::span<std::byte, mdp::wire::header_size> hb(hdr.data() + i * mdp::wire::header_size, mdp::wire::header_size);
            mdp::wire::encode_header(h, hb);
            mdp::wire::seal(hb, std::span<const std::byte>(&payload, 1), true);
        }
        int r = sendmmsg(fd, msgs.data(), BATCH, 0);
        if (r > 0) {
            total += r;
        }
        // Keep the receiver's socket buffer from overflowing.
        auto t0 = std::chrono::steady_clock::now();
        while (c.stats_snapshot().counters.rx_data_packets + 20 < total && std::chrono::steady_clock::now() - t0 < 5ms) {
            std::this_thread::yield();
        }
    }
    close(fd);

    CHECK(c.failed());
    auto e = c.last_error();
    CHECK(e.has_value());
    if (e) {
        CHECK(e->code == mdp::error_code::confirmations_overflow);
        CHECK(e->sys_errno == 0);
    }
    c.stop();
    CHECK(handler_calls.load() == 1);
    return CHECK_RESULT();
}
