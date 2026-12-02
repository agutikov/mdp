// Evidence for the buffer-layout note: UDP segmentation offload (GSO) and
// receive coalescing (GRO) with separate header and payload iovecs, and
// MSG_ZEROCOPY, on loopback. Not part of the library or the gate.
//
// usage: probe_udp_offload [datagrams]
//
// 1. scatter: 8 datagrams of [20-byte header][block] sent in one sendmsg with
//    UDP_SEGMENT from the iovecs h0,d0,h1,d1,..., received by a socket with
//    UDP_GRO into the iovecs H0,D0,H1,D1,...: do headers and payloads land in
//    their own iovecs? Also with a short last block.
// 2. rate: datagrams/s through loopback, sender thread and receiver thread,
//    sendmmsg/recvmmsg in batches of 32 against UDP_SEGMENT (32 segments per
//    sendmsg) / UDP_GRO with the scatter of (1). One run each, a rough number.
// 3. MSG_ZEROCOPY on loopback: is the completion marked "copied"?

#include <arpa/inet.h>
#include <linux/errqueue.h>
#include <netinet/in.h>
#include <netinet/udp.h>
#include <sys/socket.h>
#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <thread>
#include <vector>

#ifndef UDP_SEGMENT
#define UDP_SEGMENT 103
#endif
#ifndef UDP_GRO
#define UDP_GRO 104
#endif
#ifndef SO_ZEROCOPY
#define SO_ZEROCOPY 60
#endif
#ifndef MSG_ZEROCOPY
#define MSG_ZEROCOPY 0x4000000
#endif

namespace {

constexpr size_t H = 20;

int udp_socket(sockaddr_in& addr, int rcvbuf = 8 << 20)
{
    int s = socket(AF_INET, SOCK_DGRAM, 0);
    addr = {};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    bind(s, reinterpret_cast<sockaddr*>(&addr), sizeof(addr));
    socklen_t len = sizeof(addr);
    getsockname(s, reinterpret_cast<sockaddr*>(&addr), &len);
    setsockopt(s, SOL_SOCKET, SO_RCVBUF, &rcvbuf, sizeof(rcvbuf));
    setsockopt(s, SOL_SOCKET, SO_SNDBUF, &rcvbuf, sizeof(rcvbuf));
    timeval tv{ 0, 200000 }; // nothing blocks for longer
    setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
    return s;
}

void fill(std::vector<char>& v, int seed)
{
    for (size_t i = 0; i < v.size(); i++) {
        v[i] = static_cast<char>((seed * 131 + i * 7) & 0xff);
    }
}

// (1): one GSO send, one GRO receive with a header/payload iovec pattern.
void scatter(size_t block, size_t last_block)
{
    sockaddr_in ra, sa;
    int r = udp_socket(ra);
    int s = udp_socket(sa);
    int on = 1;
    setsockopt(r, IPPROTO_UDP, UDP_GRO, &on, sizeof(on));
    const int n = 8;
    std::vector<std::vector<char>> hs(n, std::vector<char>(H)), ds(n);
    std::vector<iovec> out;
    for (int i = 0; i < n; i++) {
        ds[i].resize(i + 1 < n ? block : last_block);
        fill(hs[i], 1000 + i);
        fill(ds[i], i);
        out.push_back({ hs[i].data(), H });
        out.push_back({ ds[i].data(), ds[i].size() });
    }
    char cbuf[CMSG_SPACE(sizeof(uint16_t))] = {};
    msghdr m = {};
    m.msg_name = &ra;
    m.msg_namelen = sizeof(ra);
    m.msg_iov = out.data();
    m.msg_iovlen = out.size();
    m.msg_control = cbuf;
    m.msg_controllen = sizeof(cbuf);
    cmsghdr* c = CMSG_FIRSTHDR(&m);
    c->cmsg_level = IPPROTO_UDP;
    c->cmsg_type = UDP_SEGMENT;
    c->cmsg_len = CMSG_LEN(sizeof(uint16_t));
    uint16_t gso = static_cast<uint16_t>(H + block);
    memcpy(CMSG_DATA(c), &gso, sizeof(gso));
    ssize_t sent = sendmsg(s, &m, 0);
    if (sent < 0) {
        printf("scatter block %zu: sendmsg with UDP_SEGMENT failed: %s\n", block, strerror(errno));
    }

    std::vector<std::vector<char>> rh(n, std::vector<char>(H)), rd(n, std::vector<char>(block));
    std::vector<iovec> in;
    for (int i = 0; i < n; i++) {
        in.push_back({ rh[i].data(), H });
        in.push_back({ rd[i].data(), block });
    }
    char rc[CMSG_SPACE(sizeof(int))] = {};
    msghdr rm = {};
    rm.msg_iov = in.data();
    rm.msg_iovlen = in.size();
    rm.msg_control = rc;
    rm.msg_controllen = sizeof(rc);
    ssize_t got = recvmsg(r, &rm, 0);
    int gro = -1;
    for (cmsghdr* x = CMSG_FIRSTHDR(&rm); x; x = CMSG_NXTHDR(&rm, x)) {
        if (x->cmsg_level == IPPROTO_UDP && x->cmsg_type == UDP_GRO) {
            memcpy(&gro, CMSG_DATA(x), sizeof(int));
        }
    }
    bool ok = got > 0;
    int datagrams = got > 0 ? static_cast<int>((static_cast<size_t>(got) + H + block - 1) / (H + block)) : 0;
    for (int i = 0; i < n && ok; i++) {
        ok = memcmp(rh[i].data(), hs[i].data(), H) == 0 && memcmp(rd[i].data(), ds[i].data(), ds[i].size()) == 0;
    }
    printf("scatter block %zu, last block %zu: sendmsg %zd bytes; one recvmsg %zd bytes (%d datagrams' worth), "
           "UDP_GRO size %d; every header and payload in its own iovec: %s\n",
           block, last_block, sent, got, datagrams, gro, ok ? "yes" : "NO");
    close(r);
    close(s);
}

// (2): datagrams/s with mmsg batches against GSO/GRO.
double rate(bool offload, size_t block, int total)
{
    sockaddr_in ra, sa;
    int r = udp_socket(ra, 64 << 20);
    int s = udp_socket(sa, 64 << 20);
    int on = 1;
    if (offload) {
        setsockopt(r, IPPROTO_UDP, UDP_GRO, &on, sizeof(on));
    }
    timeval tv{ 0, 200000 };
    setsockopt(r, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
    const int batch = 32;
    std::atomic<long> received{ 0 };
    std::atomic<bool> rx_done{ false };
    std::thread rx([&] {
        std::vector<char> hdr(H * 1024), data(block * 1024);
        std::vector<iovec> iov(2 * 1024);
        for (int i = 0; i < 1024; i++) {
            iov[2 * i] = { hdr.data() + i * H, H };
            iov[2 * i + 1] = { data.data() + i * block, block };
        }
        std::vector<mmsghdr> mm(64);
        while (received.load() < total) {
            if (offload) {
                // one message takes a coalesced train of up to 32 header/payload pairs (the sender's
                // trains are 32 segments); 32 such messages per call
                for (int i = 0; i < 32; i++) {
                    mm[i] = {};
                    mm[i].msg_hdr.msg_iov = &iov[i * 2 * 32];
                    mm[i].msg_hdr.msg_iovlen = 2 * 32;
                }
                int k = recvmmsg(r, mm.data(), 32, MSG_WAITFORONE, nullptr);
                if (k <= 0) {
                    break;
                }
                long d = 0;
                for (int i = 0; i < k; i++) {
                    d += (mm[i].msg_len + H + block - 1) / (H + block);
                }
                received += d;
            } else {
                for (int i = 0; i < 64; i++) {
                    mm[i] = {};
                    mm[i].msg_hdr.msg_iov = &iov[2 * i];
                    mm[i].msg_hdr.msg_iovlen = 2;
                }
                int k = recvmmsg(r, mm.data(), 64, MSG_WAITFORONE, nullptr);
                if (k <= 0) {
                    break;
                }
                received += k;
            }
        }
        rx_done = true;
    });
    std::vector<char> hdr(H * batch, 'h'), data(block * batch, 'd');
    std::vector<iovec> iov(2 * batch);
    for (int i = 0; i < batch; i++) {
        iov[2 * i] = { hdr.data() + i * H, H };
        iov[2 * i + 1] = { data.data() + i * block, block };
    }
    // A GSO train is at most 64 KiB of UDP payload: 32 segments at 1 KiB blocks, 15 at 4 KiB.
    const int train = std::min<int>(batch, static_cast<int>(65000 / (H + block)));
    if (offload) {
        iov.resize(2 * static_cast<size_t>(train));
    }
    auto t0 = std::chrono::steady_clock::now();
    int sent = 0;
    while (sent < total) {
        if (offload) {
            char cbuf[CMSG_SPACE(sizeof(uint16_t))] = {};
            msghdr m = {};
            m.msg_name = &ra;
            m.msg_namelen = sizeof(ra);
            m.msg_iov = iov.data();
            m.msg_iovlen = iov.size();
            m.msg_control = cbuf;
            m.msg_controllen = sizeof(cbuf);
            cmsghdr* c = CMSG_FIRSTHDR(&m);
            c->cmsg_level = IPPROTO_UDP;
            c->cmsg_type = UDP_SEGMENT;
            c->cmsg_len = CMSG_LEN(sizeof(uint16_t));
            uint16_t gso = static_cast<uint16_t>(H + block);
            memcpy(CMSG_DATA(c), &gso, sizeof(gso));
            if (sendmsg(s, &m, 0) > 0) {
                sent += train;
            } else if (errno != EAGAIN && errno != ENOBUFS) {
                printf("  (GSO send, block %zu: %s; rate not measured)\n", block, strerror(errno));
                break;
            }
        } else {
            std::vector<mmsghdr> mm(batch);
            for (int i = 0; i < batch; i++) {
                mm[i] = {};
                mm[i].msg_hdr.msg_name = &ra;
                mm[i].msg_hdr.msg_namelen = sizeof(ra);
                mm[i].msg_hdr.msg_iov = &iov[2 * i];
                mm[i].msg_hdr.msg_iovlen = 2;
            }
            int k = sendmmsg(s, mm.data(), batch, 0);
            if (k > 0) {
                sent += k;
            }
        }
        // keep the receiver's queue from overflowing (the socket buffer is capped by
        // net.core.rmem_max): a bounded lead; give up waiting when the receiver has stopped
        while (sent - received.load() > 2000 && !rx_done.load()) {
            std::this_thread::yield();
        }
    }
    rx.join();
    auto t1 = std::chrono::steady_clock::now();
    close(r);
    close(s);
    if (received.load() < sent) {
        printf("  (%s, block %zu: %ld of %d datagrams received; the receiver stopped after a 200 ms silence)\n",
               offload ? "GSO/GRO" : "mmsg", block, received.load(), sent);
    }
    return received.load() / std::chrono::duration<double>(t1 - t0).count();
}

void zerocopy()
{
    sockaddr_in ra, sa;
    int r = udp_socket(ra);
    int s = udp_socket(sa);
    int on = 1;
    if (setsockopt(s, SOL_SOCKET, SO_ZEROCOPY, &on, sizeof(on)) != 0) {
        printf("MSG_ZEROCOPY: SO_ZEROCOPY refused (%s)\n", strerror(errno));
        return;
    }
    std::vector<char> buf(H + 1024, 'z');
    for (int i = 0; i < 4; i++) {
        sendto(s, buf.data(), buf.size(), MSG_ZEROCOPY, reinterpret_cast<sockaddr*>(&ra), sizeof(ra));
    }
    usleep(20000);
    int completions = 0, copied = 0;
    for (;;) {
        char control[128];
        msghdr m = {};
        m.msg_control = control;
        m.msg_controllen = sizeof(control);
        if (recvmsg(s, &m, MSG_ERRQUEUE | MSG_DONTWAIT) < 0) {
            break;
        }
        for (cmsghdr* c = CMSG_FIRSTHDR(&m); c; c = CMSG_NXTHDR(&m, c)) {
            auto* e = reinterpret_cast<sock_extended_err*>(CMSG_DATA(c));
            if (e->ee_origin == SO_EE_ORIGIN_ZEROCOPY) {
                completions += static_cast<int>(e->ee_data - e->ee_info + 1);
                copied += (e->ee_code & SO_EE_CODE_ZEROCOPY_COPIED) ? 1 : 0;
            }
        }
    }
    printf("MSG_ZEROCOPY on loopback: %d sends completed, completion notices marked copied: %d\n", completions, copied);
    close(r);
    close(s);
}

} // namespace

int main(int argc, char** argv)
{
    setvbuf(stdout, nullptr, _IOLBF, 0);
    const int total = argc > 1 ? atoi(argv[1]) : 400000;
    scatter(1024, 1024);
    scatter(1024, 300);
    scatter(4096, 4096);
    for (size_t block : { size_t{ 1024 }, size_t{ 4096 } }) {
        double a = rate(false, block, total);
        double b = rate(true, block, total);
        printf("rate block %zu: sendmmsg/recvmmsg batches of 32: %.0f datagrams/s; UDP_SEGMENT trains (up to 32, at most 64 KiB)/UDP_GRO: %.0f datagrams/s "
               "(%.2fx)\n",
               block, a, b, b / a);
    }
    zerocopy();
    return 0;
}
