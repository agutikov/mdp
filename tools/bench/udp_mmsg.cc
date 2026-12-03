// udp_mmsg: raw UDP between two processes with sendmmsg/recvmmsg and no reliability, one-way (uni) or request/response
// (reqresp). A baseline for MDP: the rates it reports are wire rates ("raw UDP": a datagram lost is lost; nothing is
// retransmitted, confirmed or ordered), and its verdicts judge integrity and the accounting of loss, never a delivery
// guarantee. It speaks the test payload of src/peer and writes the summary, statistics, series and verdicts of mdp_peer.
//
// A message is cut into datagrams of at most --chunk payload bytes, each behind a 24-byte header (nominal chunk size, index,
// count, message id), and put together again at the receiver (at most --reassembly-limit bytes of incomplete messages
// are kept; the oldest is dropped first). --batch is the number of datagrams of one sendmmsg()/recvmmsg() call; 1 is the
// unbatched variant. At the end the receiver tells the sender how many messages it got (a report datagram, repeated with
// the sender's end marker until it arrives): that is the only confirmation there is, and what turns "sent" into
// "received or lost" in the verdicts of the sender.

#include "bench_common.h"

#include "cpu.h"

#include <CLI/CLI.hpp>

#include <arpa/inet.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

#include <algorithm>
#include <array>
#include <cerrno>
#include <csignal>
#include <cstring>
#include <deque>
#include <map>
#include <memory>
#include <set>
#include <unordered_map>

namespace {

using bench::now_ns;

volatile std::sig_atomic_t g_interrupted = 0;
void on_signal(int)
{
    g_interrupted = 1;
}

constexpr uint32_t chunk_magic = 0x31484342;  // "BCH1"
constexpr uint32_t report_magic = 0x31505242; // "BRP1"
constexpr size_t header_size = 24;

struct dgram_header
{
    uint32_t magic = 0, chunk = 0, index = 0, count = 0;
    uint64_t msg_id = 0;
};

void put_header(std::byte* p, const dgram_header& h)
{
    std::memcpy(p, &h.magic, 4); // little endian hosts only (x86, arm64)
    std::memcpy(p + 4, &h.chunk, 4);
    std::memcpy(p + 8, &h.index, 4);
    std::memcpy(p + 12, &h.count, 4);
    std::memcpy(p + 16, &h.msg_id, 8);
}

dgram_header get_header(const std::byte* p)
{
    dgram_header h;
    std::memcpy(&h.magic, p, 4);
    std::memcpy(&h.chunk, p + 4, 4);
    std::memcpy(&h.index, p + 8, 4);
    std::memcpy(&h.count, p + 12, 4);
    std::memcpy(&h.msg_id, p + 16, 8);
    return h;
}

struct udp_flags
{
    int batch = 32;
    uint32_t chunk = 1024;
    uint64_t rcvbuf = 4 * 1024 * 1024, sndbuf = 4 * 1024 * 1024;
    uint64_t reassembly_limit = 64 * 1024 * 1024;
};

uint64_t address_ref(const sockaddr_in& a)
{
    return (static_cast<uint64_t>(ntohl(a.sin_addr.s_addr)) << 16) | ntohs(a.sin_port);
}

std::string endpoint_text(const sockaddr_in& a)
{
    char ip[INET_ADDRSTRLEN] = "?";
    inet_ntop(AF_INET, &a.sin_addr, ip, sizeof(ip));
    return std::string(ip) + ":" + std::to_string(ntohs(a.sin_port));
}

sockaddr_in resolve(const std::string& host, const std::string& port)
{
    sockaddr_in a{};
    a.sin_family = AF_INET;
    a.sin_port = htons(static_cast<uint16_t>(std::stoi(port)));
    if (inet_pton(AF_INET, host.c_str(), &a.sin_addr) != 1) {
        throw std::invalid_argument("not an IPv4 address: " + host);
    }
    return a;
}

class udp_baseline
{
public:
    udp_baseline(const bench::options& o, const udp_flags& f) : o_(o), f_(f), acc_(o, "udp_mmsg")
    {
        if (f_.batch < 1 || f_.chunk < 1 || f_.chunk > 65000 - header_size) {
            throw std::invalid_argument("--batch from 1, --chunk from 1 to 64975");
        }
        std::string host, port;
        bench::split_endpoint(o_.listen, host, port);
        fd_ = socket(AF_INET, SOCK_DGRAM | SOCK_NONBLOCK, 0);
        if (fd_ < 0) {
            throw std::runtime_error(std::string("socket: ") + strerror(errno));
        }
        int one = 1;
        setsockopt(fd_, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));
        if (f_.rcvbuf) {
            int v = static_cast<int>(f_.rcvbuf);
            setsockopt(fd_, SOL_SOCKET, SO_RCVBUF, &v, sizeof(v));
        }
        if (f_.sndbuf) {
            int v = static_cast<int>(f_.sndbuf);
            setsockopt(fd_, SOL_SOCKET, SO_SNDBUF, &v, sizeof(v));
        }
        sockaddr_in local = resolve(host, port);
        if (bind(fd_, reinterpret_cast<sockaddr*>(&local), sizeof(local)) != 0) {
            throw std::runtime_error("bind " + o_.listen + ": " + strerror(errno));
        }
        socklen_t len = sizeof(local);
        getsockname(fd_, reinterpret_cast<sockaddr*>(&local), &len);
        acc_.set_listen(endpoint_text(local));
        acc_.set_id(o_.id ? o_.id : ntohs(local.sin_port));
        int rcv = 0, snd = 0;
        socklen_t l = sizeof(int);
        getsockopt(fd_, SOL_SOCKET, SO_RCVBUF, &rcv, &l);
        getsockopt(fd_, SOL_SOCKET, SO_SNDBUF, &snd, &l);
        // getsockopt reports twice what the kernel accepted (the other half is its bookkeeping)
        acc_.set_socket(static_cast<uint64_t>(rcv) / 2, static_cast<uint64_t>(snd) / 2, f_.chunk + header_size + 28);
        if (o_.sends()) {
            std::string dh, dp;
            bench::split_endpoint(o_.dest[0], dh, dp);
            dest_ = resolve(dh, dp);
        }
        slot_count_ = static_cast<size_t>(f_.batch);
        slots_.resize(slot_count_);
        pending_.reserve(static_cast<size_t>(f_.batch) + 1);
        mm_.resize(static_cast<size_t>(f_.batch));
        iov_.resize(static_cast<size_t>(f_.batch) * 2);
        rx_stride_ = header_size + f_.chunk + 1;
        rx_buf_.reset(new std::byte[rx_stride_ * static_cast<size_t>(f_.batch)]);
        rx_from_.resize(static_cast<size_t>(f_.batch));
        rx_mm_.resize(static_cast<size_t>(f_.batch));
        rx_iov_.resize(static_cast<size_t>(f_.batch));
        if (!o_.cpu.empty()) {
            peer::pin_this_thread(o_.cpu);
        }
    }

    ~udp_baseline()
    {
        if (fd_ >= 0) {
            close(fd_);
        }
    }

    int run();

private:
    struct pend
    {
        std::array<std::byte, header_size> hdr;
        const std::byte* data;
        uint32_t len;
        sockaddr_in to;
    };
    struct slot
    {
        std::unique_ptr<std::byte[]> mem;
        size_t cap = 0;
    };
    struct partial
    {
        std::unique_ptr<std::byte[]> mem;
        size_t cap = 0;
        uint32_t chunk = 0, count = 0, got = 0, last_len = 0;
        std::vector<bool> have;
        int64_t first_ns = 0;
        uint64_t seq = 0;
    };

    std::span<std::byte> next_slot(size_t size)
    {
        if (slot_pos_ == slot_count_) {
            flush();
            slot_pos_ = 0;
        }
        slot& s = slots_[slot_pos_++];
        if (s.cap < size) {
            s.mem.reset(new std::byte[size]);
            s.cap = size;
        }
        return { s.mem.get(), size };
    }

    void fail(const std::string& what)
    {
        if (errors_.find(what) == std::string::npos) {
            errors_ += (errors_.empty() ? "" : "; ") + what;
        }
        stop_ = true;
    }

    // Queues the datagrams of one message (valid until the next flush that follows a wrap of the slots).
    void enqueue(std::span<const std::byte> msg, uint64_t msg_id, const sockaddr_in& to)
    {
        const uint32_t count = static_cast<uint32_t>((msg.size() + f_.chunk - 1) / f_.chunk);
        for (uint32_t i = 0; i < count; i++) {
            pend p;
            const size_t off = static_cast<size_t>(i) * f_.chunk;
            dgram_header h;
            h.magic = chunk_magic;
            h.chunk = f_.chunk;
            h.index = i;
            h.count = count;
            h.msg_id = msg_id;
            put_header(p.hdr.data(), h);
            p.data = msg.data() + off;
            p.len = static_cast<uint32_t>(std::min<size_t>(f_.chunk, msg.size() - off));
            p.to = to;
            pending_.push_back(p);
            if (pending_.size() >= static_cast<size_t>(f_.batch)) {
                flush();
            }
        }
    }

    void flush()
    {
        size_t off = 0;
        while (off < pending_.size() && !stop_) {
            const size_t n = std::min<size_t>(pending_.size() - off, static_cast<size_t>(f_.batch));
            for (size_t i = 0; i < n; i++) {
                pend& p = pending_[off + i];
                iov_[2 * i] = { p.hdr.data(), header_size };
                iov_[2 * i + 1] = { const_cast<std::byte*>(p.data), p.len };
                mm_[i] = {};
                mm_[i].msg_hdr.msg_name = &p.to;
                mm_[i].msg_hdr.msg_namelen = sizeof(p.to);
                mm_[i].msg_hdr.msg_iov = &iov_[2 * i];
                mm_[i].msg_hdr.msg_iovlen = 2;
            }
            int r = sendmmsg(fd_, mm_.data(), static_cast<unsigned>(n), MSG_DONTWAIT);
            if (r < 0) {
                if (errno == EAGAIN || errno == ENOBUFS || errno == EINTR) {
                    pollfd w{ fd_, POLLOUT, 0 }; // the send buffer is full: wait for room
                    poll(&w, 1, 1);
                    continue;
                }
                fail(std::string("sendmmsg: ") + strerror(errno));
                break;
            }
            acc_.io_send(1, static_cast<uint64_t>(r));
            for (int i = 0; i < r; i++) {
                acc_.wire_tx_data(header_size + pending_[off + static_cast<size_t>(i)].len);
            }
            off += static_cast<size_t>(r);
        }
        pending_.clear();
    }

    void send_report(const sockaddr_in& to, const bench::report& r)
    {
        std::array<std::byte, header_size + bench::report_body_size> d{};
        dgram_header h;
        h.magic = report_magic;
        put_header(d.data(), h);
        bench::put_report(std::span<std::byte>(d.data() + header_size, bench::report_body_size), r);
        int n =
            static_cast<int>(sendto(fd_, d.data(), d.size(), MSG_DONTWAIT, reinterpret_cast<const sockaddr*>(&to), sizeof(to)));
        if (n == static_cast<int>(d.size())) {
            acc_.wire_tx_report(d.size());
            acc_.io_send(1, 1);
        }
    }

    // Takes what has arrived, waiting up to `timeout_ms` for the first datagram.
    void service(int timeout_ms)
    {
        pollfd p{ fd_, POLLIN, 0 };
        if (poll(&p, 1, timeout_ms) <= 0) {
            return;
        }
        for (int round = 0; round < 16 && !stop_; round++) {
            for (size_t i = 0; i < rx_mm_.size(); i++) {
                rx_iov_[i] = { rx_buf_.get() + i * rx_stride_, rx_stride_ };
                rx_mm_[i] = {};
                rx_mm_[i].msg_hdr.msg_name = &rx_from_[i];
                rx_mm_[i].msg_hdr.msg_namelen = sizeof(sockaddr_in);
                rx_mm_[i].msg_hdr.msg_iov = &rx_iov_[i];
                rx_mm_[i].msg_hdr.msg_iovlen = 1;
            }
            int n = recvmmsg(fd_, rx_mm_.data(), static_cast<unsigned>(rx_mm_.size()), MSG_DONTWAIT, nullptr);
            if (n <= 0) {
                if (n < 0 && errno != EAGAIN && errno != EINTR) {
                    fail(std::string("recvmmsg: ") + strerror(errno));
                }
                break;
            }
            acc_.io_recv(1, static_cast<uint64_t>(n));
            for (int i = 0; i < n; i++) {
                on_datagram(rx_buf_.get() + static_cast<size_t>(i) * rx_stride_,
                            rx_mm_[static_cast<size_t>(i)].msg_len,
                            rx_from_[static_cast<size_t>(i)]);
            }
            if (static_cast<size_t>(n) < rx_mm_.size()) {
                break;
            }
        }
        flush(); // the responses to what was just taken
    }

    void on_datagram(const std::byte* d, size_t len, const sockaddr_in& from)
    {
        if (len < header_size) {
            acc_.wire_rx_malformed(len, true);
            return;
        }
        dgram_header h = get_header(d);
        if (h.magic == report_magic && len == header_size + bench::report_body_size) {
            bench::report r;
            if (bench::get_report(std::span<const std::byte>(d + header_size, bench::report_body_size), r)) {
                acc_.wire_rx_report(len);
                acc_.apply_report(r, address_ref(from));
                return;
            }
        }
        if (h.magic != chunk_magic || h.count == 0 || h.index >= h.count || h.chunk == 0 || len - header_size > h.chunk ||
            (h.index + 1 < h.count && len - header_size != h.chunk)) {
            acc_.wire_rx_malformed(len, false);
            return;
        }
        acc_.wire_rx_data(len);
        const size_t body = len - header_size;
        if (h.count == 1) {
            deliver(from, std::span<const std::byte>(d + header_size, body));
            return;
        }
        const auto key = std::make_pair(address_ref(from), h.msg_id);
        auto it = partial_.find(key);
        if (it == partial_.end()) {
            const size_t cap = static_cast<size_t>(h.count) * h.chunk;
            if (cap > f_.reassembly_limit) {
                acc_.wire_rx_malformed(0, false); // larger than all that may be held: never completes
                return;
            }
            while (held_ + cap > f_.reassembly_limit && !partial_.empty()) {
                evict_oldest();
            }
            partial e;
            e.mem.reset(new std::byte[cap]);
            e.cap = cap;
            e.chunk = h.chunk;
            e.count = h.count;
            e.have.assign(h.count, false);
            e.first_ns = now_ns();
            held_ += cap;
            it = partial_.emplace(key, std::move(e)).first;
        }
        partial& e = it->second;
        if (h.count != e.count || h.chunk != e.chunk || e.have[h.index]) {
            return; // a copy, or a message that contradicts itself: nothing is added
        }
        e.have[h.index] = true;
        e.got++;
        std::memcpy(e.mem.get() + static_cast<size_t>(h.index) * e.chunk, d + header_size, body);
        if (h.index + 1 == e.count) {
            e.last_len = static_cast<uint32_t>(body);
        }
        if (e.got == e.count) {
            const size_t total = static_cast<size_t>(e.count - 1) * e.chunk + e.last_len;
            deliver(from, std::span<const std::byte>(e.mem.get(), total));
            held_ -= e.cap;
            partial_.erase(it);
        }
        acc_.set_gauges(partial_.size(), held_);
    }

    void evict_oldest()
    {
        auto oldest = partial_.begin();
        for (auto it = partial_.begin(); it != partial_.end(); ++it) {
            if (it->second.first_ns < oldest->second.first_ns) {
                oldest = it;
            }
        }
        held_ -= oldest->second.cap;
        partial_.erase(oldest);
        acc_.reassembly_expired(1);
    }

    void expire(int64_t now)
    {
        for (auto it = partial_.begin(); it != partial_.end();) {
            if (now - it->second.first_ns > 2'000'000'000) {
                held_ -= it->second.cap;
                it = partial_.erase(it);
                acc_.reassembly_expired(1);
            } else {
                ++it;
            }
        }
        acc_.set_gauges(partial_.size(), held_);
    }

    // One whole message arrived.
    void deliver(const sockaddr_in& from, std::span<const std::byte> msg)
    {
        // The sender repeats its end marker until the report reaches it: a repeat is answered, not counted as a message.
        if (msg.size() >= payload::header_size) {
            uint64_t magic = 0;
            uint32_t kind = 0, src = 0;
            std::memcpy(&magic, msg.data(), 8);
            std::memcpy(&kind, msg.data() + 8, 4);
            std::memcpy(&src, msg.data() + 12, 4);
            if (magic == payload::magic && kind == static_cast<uint32_t>(payload::kind::eos) &&
                eos_from_.count(address_ref(from))) {
                send_report(from, acc_.make_report(src, 0));
                return;
            }
        }
        auto r = acc_.received(address_ref(from), msg);
        if (r.v != peer::verdict::ok && r.v != peer::verdict::control) {
            return;
        }
        if (r.v == peer::verdict::control) {
            eos_from_.insert(address_ref(from));
            send_report(from,
                        acc_.make_report(r.h.src, 0)); // every end marker is answered: the sender repeats it until this arrives
            return;
        }
        if (r.h.k == payload::kind::response) {
            responder_src_ = r.h.src;
            auto it = open_.find(r.h.ref_seq);
            if (it == open_.end()) {
                acc_.late_response();
            } else {
                open_.erase(it);
            }
        } else if (r.h.k == payload::kind::request && o_.responder()) {
            acc_.spend_work();
            const uint64_t seq = ++resp_seq_[address_ref(from)]; // one stream of responses per requester
            auto buf = next_slot(msg.size());
            acc_.build(buf, payload::kind::response, seq, r.h.seq, r.h.send_ts);
            acc_.sent_response(buf.size());
            enqueue(buf, seq * 4 + static_cast<uint64_t>(payload::kind::response), from);
        }
    }

    void tick(int64_t now)
    {
        acc_.tick(now);
        if (now - last_expire_ns_ > 100'000'000) {
            expire(now);
            last_expire_ns_ = now;
        }
    }

    void expire_requests(int64_t now)
    {
        while (!order_.empty() && now - order_.front().second > o_.request_timeout_ns) {
            if (open_.erase(order_.front().first)) {
                acc_.request_timed_out();
            }
            order_.pop_front();
        }
    }

    int run_sender();
    int run_receiver();
    int end(bool drained);

    bench::options o_;
    udp_flags f_;
    bench::account acc_;
    int fd_ = -1;
    sockaddr_in dest_{};
    std::set<uint64_t> eos_from_; // sources whose end marker was taken
    bool stop_ = false;
    std::string errors_;

    std::vector<slot> slots_;
    size_t slot_count_ = 0, slot_pos_ = 0;
    std::vector<pend> pending_;
    std::vector<mmsghdr> mm_;
    std::vector<iovec> iov_;
    size_t rx_stride_ = 0;
    std::unique_ptr<std::byte[]> rx_buf_;
    std::vector<sockaddr_in> rx_from_;
    std::vector<mmsghdr> rx_mm_;
    std::vector<iovec> rx_iov_;
    std::map<std::pair<uint64_t, uint64_t>, partial> partial_;
    uint64_t held_ = 0;
    int64_t last_expire_ns_ = 0;

    std::map<uint64_t, uint64_t>
        resp_seq_; // by requester address: each requester's verifier expects its own stream, 1, 2, 3 ...
    uint32_t responder_src_ = 0;
    std::unordered_map<uint64_t, int64_t> open_; // requests sent and not answered
    std::deque<std::pair<uint64_t, int64_t>> order_;
};

int udp_baseline::end(bool drained)
{
    flush();
    bench::finish_info fi;
    fi.drain_completed = drained && errors_.empty();
    fi.transport_quiet = errors_.empty();
    fi.errors = errors_;
    // messages whose fate the sender never learned: no report arrived
    if (acc_.app_sent() > 0 && !acc_.report_applied()) {
        fi.outstanding_at_stop = acc_.app_sent();
    }
    fi.limit_reassembly_bytes = f_.reassembly_limit;
    fi.limit_incomplete_messages = 1u << 20;
    fi.incomplete_messages = partial_.size();
    fi.reassembly_bytes = held_;
    fi.wire_rate_only = true;
    char settings[200];
    snprintf(settings,
             sizeof(settings),
             "transport=udp;batch=%d;chunk=%u;rcvbuf=%llu;sndbuf=%llu;reassembly_limit=%llu",
             f_.batch,
             f_.chunk,
             static_cast<unsigned long long>(f_.rcvbuf),
             static_cast<unsigned long long>(f_.sndbuf),
             static_cast<unsigned long long>(f_.reassembly_limit));
    fi.settings = settings;
    return acc_.finish(fi);
}

int udp_baseline::run_sender()
{
    const int64_t start = now_ns();
    acc_.begin();
    const uint64_t size = acc_.size();
    const bool reqresp = o_.requester();
    uint64_t seq = 0;
    const double interval_ns = o_.rate > 0 ? 1e9 / o_.rate : 0;
    int64_t next_due = start;
    while (!stop_ && !g_interrupted) {
        const int64_t now = now_ns();
        tick(now);
        if ((o_.count > 0 && seq >= static_cast<uint64_t>(o_.count)) || (o_.duration_ns > 0 && now - start >= o_.duration_ns)) {
            break;
        }
        if (reqresp) {
            expire_requests(now);
            if (open_.size() >= o_.outstanding) {
                flush();
                service(1);
                continue;
            }
        }
        if (interval_ns > 0 && now < next_due) {
            flush();
            service(static_cast<int>(std::max<int64_t>(0, (next_due - now) / 1'000'000)));
            continue;
        }
        auto buf = next_slot(size);
        const uint64_t id = ++seq;
        const auto kind = reqresp ? payload::kind::request : payload::kind::data;
        acc_.build(buf, kind, id, 0, 0);
        acc_.sent_load(size, reqresp);
        acc_.progress_made(now);
        if (reqresp) {
            const int64_t t = now_ns();
            open_[id] = t;
            order_.emplace_back(id, t);
        }
        enqueue(buf, id * 4 + static_cast<uint64_t>(kind), dest_);
        if (interval_ns > 0) {
            next_due = start + static_cast<int64_t>(static_cast<double>(seq) * interval_ns);
        }
    }
    flush();
    acc_.generation_ended();
    // the answers still owed, then the end marker until the report arrives
    const int64_t drain_end = now_ns() + o_.drain_timeout_ns;
    while (reqresp && !open_.empty() && !stop_ && now_ns() < drain_end && !g_interrupted) {
        expire_requests(now_ns());
        tick(now_ns());
        service(1);
    }
    const uint64_t eos_id = static_cast<uint64_t>(payload::kind::eos);
    bool eos_counted = false;
    while (!stop_ && !acc_.report_applied() && now_ns() < drain_end && !g_interrupted) {
        auto buf = next_slot(payload::header_size);
        acc_.build(buf, payload::kind::eos, 0, acc_.load_sent(), 0);
        if (!eos_counted) {
            acc_.sent_eos();
            eos_counted = true;
        }
        enqueue(buf, eos_id, dest_);
        flush();
        if (reqresp && responder_src_ != 0) {
            send_report(dest_, acc_.make_report(responder_src_, 1)); // what the responder is owed: its responses
        }
        const int64_t until = now_ns() + 10'000'000;
        while (now_ns() < until && !acc_.report_applied() && !stop_) {
            tick(now_ns());
            service(2);
        }
    }
    return end(acc_.report_applied() && open_.empty());
}

int udp_baseline::run_receiver()
{
    acc_.begin();
    const int64_t start = now_ns();
    int64_t complete_at = 0;
    while (!stop_ && !g_interrupted) {
        const int64_t now = now_ns();
        tick(now);
        service(5);
        const int64_t t = now_ns();
        if (o_.duration_ns > 0 && t - start >= o_.duration_ns) {
            break;
        }
        if (o_.expect_sources > 0 && acc_.sources_complete()) {
            if (complete_at == 0) {
                complete_at = t;
            }
            // keep answering end markers until the sender has stopped sending them
            if (t - std::max(complete_at, acc_.last_rx_ns()) > o_.linger_ns) {
                break;
            }
        }
        if (o_.expect_sources > 0 && t - start > o_.drain_timeout_ns + o_.duration_ns && complete_at == 0 &&
            acc_.rx_messages() == 0) {
            break; // nobody came
        }
    }
    flush();
    const bool drained = (o_.expect_sources == 0 || acc_.sources_complete()) && (acc_.app_sent() == 0 || acc_.report_applied());
    return end(drained);
}

int udp_baseline::run()
{
    signal(SIGINT, on_signal);
    signal(SIGTERM, on_signal);
    if (!o_.quiet) {
        printf("udp_mmsg listening on %s\n",
               endpoint_text([&] {
                   sockaddr_in a{};
                   socklen_t l = sizeof(a);
                   getsockname(fd_, reinterpret_cast<sockaddr*>(&a), &l);
                   return a;
               }())
                   .c_str());
        fflush(stdout);
    }
    return o_.sends() ? run_sender() : run_receiver();
}

} // namespace

int main(int argc, char** argv)
{
    CLI::App app{
        "udp_mmsg: raw UDP with sendmmsg/recvmmsg, one-way or request/response, no reliability (a wire-rate baseline)"
    };
    bench::options o;
    o.tool = "udp_mmsg";
    udp_flags f;
    bench::add_common_options(app, o);
    app.add_option("--batch", f.batch, "Datagrams per sendmmsg()/recvmmsg() call (1: unbatched)")->capture_default_str();
    app.add_option("--chunk", f.chunk, "Payload bytes per datagram; a larger message is cut into several")
        ->capture_default_str();
    app.add_option("--rcvbuf", f.rcvbuf, "SO_RCVBUF requested")->transform(CLI::AsSizeValue(false))->capture_default_str();
    app.add_option("--sndbuf", f.sndbuf, "SO_SNDBUF requested")->transform(CLI::AsSizeValue(false))->capture_default_str();
    app.add_option("--reassembly-limit", f.reassembly_limit, "Bytes of incomplete messages kept")
        ->transform(CLI::AsSizeValue(false))
        ->capture_default_str();
    CLI11_PARSE(app, argc, argv);
    try {
        bench::finalize(o);
        udp_baseline b(o, f);
        return b.run();
    } catch (const std::exception& e) {
        fprintf(stderr, "udp_mmsg: %s\n", e.what());
        return 2;
    }
}
