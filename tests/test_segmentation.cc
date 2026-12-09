// Sending equal datagrams to one peer as one message with UDP_SEGMENT (config keys send_segmentation and
// send_segmentation_max_message), and taking several as one message with UDP_GRO (receive_coalescing).
//
// sendmmsg() and setsockopt() are defined in this executable. The first looks at every message that leaves an instance,
// checks the rules of the kernel for a segmented one (at most 64 segments and 65507 bytes, every segment the segment size
// but the last, which is not larger), counts them, and can fail one with a chosen error. The second can refuse the
// UDP_SEGMENT option as a kernel without it would. With segmentation on the traffic below is sent that way, with it off
// never; the blocks of a message above the limit are never joined; an error that says segmentation is not taken turns it
// off, any other does not; the messages that arrive are the same in every case, for every block size. recvmmsg() is defined
// here too and counts the messages that arrive joined; what a context counts for the datagrams of a joined message, the ones
// too long for its block size among them, is what it counts for the same datagrams sent one by one.
#include "check.h"
#include "mdp/context.h"
#include "wire.h"

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <dlfcn.h>
#include <linux/udp.h>
#include <netinet/in.h>
#include <random>
#include <string>
#include <sys/socket.h>
#include <thread>
#include <unistd.h>
#include <vector>

using namespace std::chrono_literals;

static std::atomic<uint64_t> segmented_messages{ 0 };
static std::atomic<uint64_t> segmented_datagrams{ 0 };
static std::atomic<uint64_t> segmented_blocks{ 0 };
static std::atomic<uint64_t> rule_violations{ 0 };
// The error the next segmented message fails with (0: none), and what the socket it was on did afterwards.
static std::atomic<int> fail_with{ 0 };
static std::atomic<int> failed_fd{ -1 };
static std::atomic<uint64_t> segmented_after_failure{ 0 };
static std::atomic<bool> refuse_option{ false };
static std::atomic<uint64_t> coalesced_messages{ 0 };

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

// The iovecs of a message are pairs (header, payload): a datagram each.
static void check_segmented(const struct mmsghdr& m, size_t segment)
{
    const auto& h = m.msg_hdr;
    size_t bytes = 0;
    for (size_t k = 0; k < h.msg_iovlen; k++) {
        bytes += h.msg_iov[k].iov_len;
    }
    const size_t datagrams = (bytes + segment - 1) / segment;
    bool ok = h.msg_iovlen % 2 == 0 && datagrams >= 2 && datagrams <= 64 && bytes <= 65507 && h.msg_iovlen == 2 * datagrams;
    for (size_t d = 0; ok && d < datagrams; d++) {
        const size_t own = h.msg_iov[2 * d].iov_len + h.msg_iov[(2 * d) + 1].iov_len;
        ok = d + 1 < datagrams ? own == segment : own <= segment && own > 0;
        const auto* header = static_cast<const std::byte*>(h.msg_iov[2 * d].iov_base);
        const auto flags =
            mdp::wire::decode_header(std::span<const std::byte, mdp::wire::header_size>(header, mdp::wire::header_size)).flags;
        if ((flags & mdp::wire::flag_service) == 0 && (flags & mdp::wire::flag_multipart) != 0) {
            segmented_blocks++;
        }
    }
    if (!ok) {
        rule_violations++;
    }
    segmented_messages++;
    segmented_datagrams += datagrams;
}

extern "C" int sendmmsg(int fd, struct mmsghdr* msgs, unsigned vlen, int flags)
{
    static auto real = reinterpret_cast<int (*)(int, struct mmsghdr*, unsigned, int)>(dlsym(RTLD_NEXT, "sendmmsg"));
    for (unsigned i = 0; i < vlen; i++) {
        const size_t segment = segment_of(msgs[i]);
        if (segment == 0) {
            continue;
        }
        const int err = fail_with.exchange(0);
        if (err != 0) {
            // Nothing of this call is sent: the kernel reports an error only when it took no message.
            failed_fd = fd;
            errno = err;
            return -1;
        }
        if (fd == failed_fd) {
            segmented_after_failure++;
        }
        check_segmented(msgs[i], segment);
    }
    return real(fd, msgs, vlen, flags);
}

extern "C" int recvmmsg(int fd, struct mmsghdr* msgs, unsigned vlen, int flags, struct timespec* to)
{
    static auto real =
        reinterpret_cast<int (*)(int, struct mmsghdr*, unsigned, int, struct timespec*)>(dlsym(RTLD_NEXT, "recvmmsg"));
    const int r = real(fd, msgs, vlen, flags, to);
    for (int i = 0; i < r; i++) {
        msghdr h = msgs[i].msg_hdr;
        for (cmsghdr* c = CMSG_FIRSTHDR(&h); c != nullptr; c = CMSG_NXTHDR(&h, c)) {
            if (c->cmsg_level == IPPROTO_UDP && c->cmsg_type == UDP_GRO) {
                coalesced_messages++;
            }
        }
    }
    return r;
}

extern "C" int setsockopt(int fd, int level, int name, const void* value, socklen_t len) noexcept
{
    static auto real = reinterpret_cast<int (*)(int, int, int, const void*, socklen_t)>(dlsym(RTLD_NEXT, "setsockopt"));
    if (refuse_option && level == IPPROTO_UDP && name == UDP_SEGMENT) {
        errno = ENOPROTOOPT;
        return -1;
    }
    return real(fd, level, name, value, len);
}

static mdp::config node(size_t block, const std::string& keys)
{
    mdp::config cfg = mdp::config::from_string("packet_retransmission_timeout=20ms\n"
                                               "peer_heartbeat_delay=5ms\n"
                                               "log_level=off\n"
                                               "max_peers=2\n"
                                               "block_size=" +
                                               std::to_string(block) + "\n" + keys);
    cfg.listen = mdp::resolve("127.0.0.1", "0");
    return cfg;
}

static uint64_t fnv(const std::byte* p, size_t n)
{
    uint64_t sum = 14695981039346656037ULL;
    for (size_t i = 0; i < n; i++) {
        sum = (sum ^ static_cast<uint8_t>(p[i])) * 1099511628211ULL;
    }
    return sum;
}

// Sends `count` messages of sizes from one block up to three blocks (the same sequence for every setting), so the batches
// hold runs of equal datagrams and runs that end in a shorter one; every one must arrive with its bytes.
static void run(size_t block, const std::string& keys, size_t count)
{
    segmented_messages = 0;
    segmented_datagrams = 0;
    segmented_blocks = 0;
    segmented_after_failure = 0;
    failed_fd = -1;
    coalesced_messages = 0;
    mdp::context a(node(block, keys));
    mdp::context b(node(block, keys));
    const mdp::peer_id pb = a.connect(b.local_endpoint());
    std::mt19937_64 rng(block);
    std::vector<mdp::buffer> messages;
    uint64_t expected = 0;
    for (size_t n = 0; n < count; n++) {
        const size_t size = std::max<size_t>(8, 1 + (rng() % (3 * block)));
        mdp::buffer m(size);
        std::memset(m.data(), static_cast<int>(n & 0xFF), size);
        std::memcpy(m.data(), &n, sizeof(n));
        expected += fnv(m.data(), size) ^ n;
        messages.push_back(std::move(m));
    }
    // Queued before the threads start: the first rounds are full.
    for (const auto& m : messages) {
        CHECK(a.send(pb, m.cspan()).status == mdp::send_status::ok);
    }
    a.start();
    b.start();
    uint64_t got = 0;
    size_t received = 0;
    std::vector<mdp::received_message> in;
    const auto end = std::chrono::steady_clock::now() + 30s;
    while (received < count && std::chrono::steady_clock::now() < end) {
        b.receive(in, 1000, 5ms);
        for (const auto& r : in) {
            uint64_t n = 0;
            std::memcpy(&n, r.payload.data(), sizeof(n));
            got += fnv(r.payload.data(), r.payload.size()) ^ n;
            received++;
        }
        in.clear();
    }
    CHECK_EQ(received, count);
    CHECK_EQ(got, expected);
    CHECK_EQ(rule_violations.load(), uint64_t{ 0 });
    CHECK(!a.failed());
    CHECK(!b.failed());
}

// `count` datagrams of `size` bytes and one of `last` from one socket to a context, joined into one message or each alone;
// returns what the context counted for them. They are shorter than a header or no datagram of the protocol: malformed.
static mdp::stats counted(bool coalescing, bool joined, size_t size, size_t count, size_t last)
{
    mdp::context a(node(1024, std::string("receive_coalescing=") + (coalescing ? "true" : "false")));
    const int fd = ::socket(AF_INET, SOCK_DGRAM, 0);
    const mdp::endpoint to = a.local_endpoint();
    CHECK(::connect(fd, to.data(), static_cast<socklen_t>(to.size())) == 0);
    const std::string bytes((size * count) + last, 'x');
    if (joined) {
        const int segment = static_cast<int>(size);
        CHECK(::setsockopt(fd, IPPROTO_UDP, UDP_SEGMENT, &segment, sizeof(segment)) == 0);
        CHECK(::send(fd, bytes.data(), bytes.size(), 0) == static_cast<ssize_t>(bytes.size()));
    } else {
        for (size_t i = 0; i < count; i++) {
            CHECK(::send(fd, bytes.data(), size, 0) == static_cast<ssize_t>(size));
        }
        CHECK(::send(fd, bytes.data(), last, 0) == static_cast<ssize_t>(last));
    }
    ::close(fd);
    a.start();
    const auto end = std::chrono::steady_clock::now() + 10s;
    while (a.stats_snapshot().counters.rx_packets < count + 1 && std::chrono::steady_clock::now() < end) {
        std::this_thread::sleep_for(2ms);
    }
    auto s = a.stats_snapshot();
    a.stop();
    return s;
}

static void same_counts_joined_or_not()
{
    // 8 bytes: shorter than a header. 600: a header whose size exceeds the datagram. 3000: longer than a datagram of 1K
    // blocks, cut to it and handled as truncated.
    for (const size_t size : { size_t(8), size_t(600), size_t(3000) }) {
        const auto want = counted(false, false, size, 5, 4);
        CHECK_EQ(want.counters.rx_packets, 6u);
        CHECK_EQ(want.io.recvmmsg_datagrams, 6u);
        for (const bool coalescing : { false, true }) {
            coalesced_messages = 0;
            const auto got = counted(coalescing, true, size, 5, 4);
            CHECK_EQ(coalesced_messages.load(), uint64_t{ coalescing ? 1U : 0U });
            CHECK_EQ(got.counters.rx_packets, want.counters.rx_packets);
            CHECK_EQ(got.counters.rx_bytes, want.counters.rx_bytes);
            CHECK_EQ(got.counters.rx_malformed_packets, want.counters.rx_malformed_packets);
            CHECK_EQ(got.counters.rx_malformed_bytes, want.counters.rx_malformed_bytes);
            CHECK_EQ(got.counters.malformed_short_header, want.counters.malformed_short_header);
            CHECK_EQ(got.counters.malformed_size_exceeds_datagram, want.counters.malformed_size_exceeds_datagram);
            CHECK_EQ(got.io.recvmmsg_datagrams, want.io.recvmmsg_datagrams);
        }
    }
}

int main()
{
    constexpr size_t count = 3000;
    for (const size_t block : { size_t(1024), size_t(4096), size_t(8192) }) {
        run(block, "send_segmentation=true", count);
        CHECK(segmented_messages.load() > 0);
        CHECK(segmented_datagrams.load() > segmented_messages.load());
        CHECK(segmented_blocks.load() > 0);

        run(block, "send_segmentation=false", count);
        CHECK_EQ(segmented_messages.load(), uint64_t{ 0 });

        // Joined datagrams arrive joined where the receiver asks for it; the same messages either way.
        run(block, "receive_coalescing=true", count);
        CHECK(coalesced_messages.load() > 0);
        run(block, "receive_coalescing=false", count);
        CHECK_EQ(coalesced_messages.load(), uint64_t{ 0 });

        // Messages of one block are joined, the blocks of longer ones are not.
        run(block, "send_segmentation_max_message=" + std::to_string(block), count);
        CHECK(segmented_messages.load() > 0);
        CHECK_EQ(segmented_blocks.load(), uint64_t{ 0 });
    }

    // An error that is not about segmentation: the datagrams go out one by one once, and are joined again after.
    fail_with = ENOBUFS;
    run(4096, "send_segmentation=true", count);
    CHECK_EQ(fail_with.load(), 0);
    CHECK(segmented_after_failure.load() > 0);

    // Errors that say segmentation is not taken: off for the instance, and nothing is lost.
    for (const int err : { EINVAL, EIO }) {
        fail_with = err;
        run(4096, "send_segmentation=true", count);
        CHECK_EQ(fail_with.load(), 0);
        CHECK_EQ(segmented_after_failure.load(), uint64_t{ 0 });
    }

    // A kernel without the option is never given a joined message.
    refuse_option = true;
    run(4096, "send_segmentation=true", count);
    CHECK_EQ(segmented_messages.load(), uint64_t{ 0 });
    refuse_option = false;

    same_counts_joined_or_not();
    return CHECK_RESULT();
}
