// Sending equal datagrams to one peer as one message with UDP_SEGMENT (config key send_segmentation).
//
// A sendmmsg() interposed in this executable looks at every message that leaves the instance and checks the rules of the
// kernel for it (at most 64 segments and 65507 bytes, every segment the segment size but the last, which is not larger),
// and counts the datagrams that went in segmented messages. With the key true the traffic below is sent that way, with it
// false never; the messages that arrive are the same either way, for every block size.
#include "check.h"
#include "mdp/context.h"
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <dlfcn.h>
#include <linux/udp.h>
#include <map>
#include <netinet/in.h>
#include <random>
#include <sys/socket.h>
#include <thread>
#include <vector>

using namespace std::chrono_literals;

static std::atomic<uint64_t> segmented_messages{ 0 };
static std::atomic<uint64_t> segmented_datagrams{ 0 };
static std::atomic<uint64_t> plain_messages{ 0 };
static std::atomic<uint64_t> rule_violations{ 0 };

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

extern "C" int sendmmsg(int fd, struct mmsghdr* msgs, unsigned vlen, int flags)
{
    static auto real = reinterpret_cast<int (*)(int, struct mmsghdr*, unsigned, int)>(dlsym(RTLD_NEXT, "sendmmsg"));
    for (unsigned i = 0; i < vlen; i++) {
        const size_t segment = segment_of(msgs[i]);
        if (segment == 0) {
            plain_messages++;
            continue;
        }
        // The iovecs are pairs (header, payload): a datagram each.
        const auto& h = msgs[i].msg_hdr;
        size_t bytes = 0;
        for (size_t k = 0; k < h.msg_iovlen; k++) {
            bytes += h.msg_iov[k].iov_len;
        }
        const size_t datagrams = (bytes + segment - 1) / segment;
        bool ok = h.msg_iovlen % 2 == 0 && datagrams >= 2 && datagrams <= 64 && bytes <= 65507 && h.msg_iovlen == 2 * datagrams;
        for (size_t d = 0; ok && d < datagrams; d++) {
            const size_t own = h.msg_iov[2 * d].iov_len + h.msg_iov[2 * d + 1].iov_len;
            ok = d + 1 < datagrams ? own == segment : own <= segment && own > 0;
        }
        if (!ok) {
            rule_violations++;
        }
        segmented_messages++;
        segmented_datagrams += datagrams;
    }
    return real(fd, msgs, vlen, flags);
}

static mdp::config node(size_t block, bool segmentation)
{
    mdp::config cfg = mdp::config::from_string("packet_retransmission_timeout=20ms\n"
                                               "peer_heartbeat_delay=5ms\n"
                                               "log_level=off\n"
                                               "block_size=" +
                                               std::to_string(block) + "\nsend_segmentation=" + (segmentation ? "true" : "false"));
    cfg.listen = mdp::resolve("127.0.0.1", "0");
    return cfg;
}

// Sends `count` messages of sizes from one block up to three blocks (the same sequence for every setting), so the batches
// hold runs of equal datagrams and runs that end in a shorter one; returns the hash of what arrived, by message order.
static uint64_t run(size_t block, bool segmentation, size_t count, bool& all_arrived)
{
    mdp::context a(node(block, segmentation));
    mdp::context b(node(block, segmentation));
    a.start();
    b.start();
    const mdp::peer_id pb = a.connect(b.local_endpoint());
    std::mt19937_64 rng(block);
    std::map<uint64_t, uint64_t> sums; // by the first 8 bytes of the payload: the message number
    uint64_t expected = 0;
    for (size_t n = 0; n < count; n++) {
        const size_t size = std::max<size_t>(8, 1 + rng() % (3 * block));
        mdp::buffer m(size);
        std::memset(m.data(), static_cast<int>(n & 0xFF), size);
        std::memcpy(m.data(), &n, sizeof(n));
        uint64_t sum = 14695981039346656037ULL;
        for (size_t i = 0; i < size; i++) {
            sum = (sum ^ static_cast<uint8_t>(m.data()[i])) * 1099511628211ULL;
        }
        expected += sum ^ n;
        for (;;) {
            const auto r = a.send(pb, m.cspan());
            if (r.status == mdp::send_status::ok) {
                break;
            }
            std::this_thread::sleep_for(1ms);
        }
    }
    uint64_t got = 0;
    size_t received = 0;
    std::vector<mdp::received_message> in;
    const auto end = std::chrono::steady_clock::now() + 30s;
    while (received < count && std::chrono::steady_clock::now() < end) {
        b.receive(in, 1000, 5ms);
        for (const auto& r : in) {
            uint64_t n = 0;
            std::memcpy(&n, r.payload.data(), sizeof(n));
            uint64_t sum = 14695981039346656037ULL;
            for (size_t i = 0; i < r.payload.size(); i++) {
                sum = (sum ^ static_cast<uint8_t>(r.payload.data()[i])) * 1099511628211ULL;
            }
            got += sum ^ n;
            received++;
        }
        in.clear();
    }
    all_arrived = received == count && got == expected;
    CHECK(!a.failed());
    CHECK(!b.failed());
    return got;
}

int main()
{
    for (size_t block : { size_t(1024), size_t(4096), size_t(8192) }) {
        uint64_t hash[2] = {};
        for (const bool segmentation : { true, false }) {
            segmented_messages = 0;
            segmented_datagrams = 0;
            rule_violations = 0;
            bool arrived = false;
            hash[segmentation ? 0 : 1] = run(block, segmentation, 3000, arrived);
            CHECK(arrived);
            CHECK_EQ(rule_violations.load(), uint64_t{ 0 });
            if (segmentation) {
                CHECK(segmented_messages.load() > 0);
                CHECK(segmented_datagrams.load() > segmented_messages.load());
            } else {
                CHECK_EQ(segmented_messages.load(), uint64_t{ 0 });
            }
        }
        CHECK_EQ(hash[0], hash[1]);
    }
    return CHECK_RESULT();
}
