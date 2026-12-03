// tcp_framed: length-prefixed messages over TCP, one connection per pair of peers, one-way (uni) or request/response
// (reqresp, --outstanding requests open). The baseline Q-013 compares MDP against: a stream the kernel keeps in order and
// retransmits, and a thin framing (a 4-byte little endian length, then the message) on top. It speaks the test payload of
// src/peer and writes the summary, statistics, series and verdicts of mdp_peer.
//
// --batch is the number of frames handed to one writev() call (1: one call per message), --cork wraps each batch in
// TCP_CORK, --bufsize is the size of one read() (64 B to 128 KiB; a message is taken out of the stream whatever its
// size), --nodelay is TCP_NODELAY, --sndbuf and --rcvbuf set the socket buffers (0: the kernel's own). A "packet" in
// the statistics is a frame. At the end the receiver reports how many messages it got (one more frame), so that the sender's
// accounting of what was confirmed is the same as for every baseline; TCP delivers or the connection fails.

#include "bench_common.h"

#include "cpu.h"

#include <CLI/CLI.hpp>

#include <arpa/inet.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/uio.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <csignal>
#include <cstring>
#include <deque>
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

struct tcp_flags
{
    uint64_t bufsize = 64 * 1024;
    int batch = 1;
    bool cork = false;
    bool nodelay = true;
    uint64_t sndbuf = 0, rcvbuf = 0;
};

constexpr uint32_t max_frame = 1u << 30;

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

std::string endpoint_text(const sockaddr_in& a)
{
    char ip[INET_ADDRSTRLEN] = "?";
    inet_ntop(AF_INET, &a.sin_addr, ip, sizeof(ip));
    return std::string(ip) + ":" + std::to_string(ntohs(a.sin_port));
}

struct frame
{
    std::unique_ptr<std::byte[]> mem; // the message
    size_t cap = 0;
    uint32_t len = 0;
    uint8_t hdr[4];
    bool report = false;
};

struct connection
{
    int fd = -1;
    uint64_t id = 0;
    std::deque<frame> tx;
    size_t tx_off = 0; // bytes of the first frame (header included) already written
    // the stream being cut into frames
    uint8_t hdr[4];
    size_t hdr_have = 0;
    uint32_t want = 0;
    size_t body_have = 0;
    bool in_body = false;
    std::unique_ptr<std::byte[]> msg;
    size_t msg_cap = 0;
    bool eof = false;
    bool eos_seen = false;
    uint32_t peer_src = 0;
    uint64_t resp_seq =
        0; // the responses sent on this connection: each requester's verifier expects its own stream, 1, 2, 3 ...
};

class tcp_baseline
{
public:
    tcp_baseline(const bench::options& o, const tcp_flags& f) : o_(o), f_(f), acc_(o, "tcp_framed")
    {
        if (f_.batch < 1 || f_.batch > 512) {
            throw std::invalid_argument("--batch from 1 to 512");
        }
        if (f_.bufsize < 64 || f_.bufsize > 128 * 1024) {
            throw std::invalid_argument("--bufsize from 64 B to 128 KiB");
        }
        rbuf_.reset(new std::byte[f_.bufsize]);
        if (!o_.cpu.empty()) {
            peer::pin_this_thread(o_.cpu);
        }
    }

    ~tcp_baseline()
    {
        for (auto& c : conns_) {
            if (c->fd >= 0) {
                close(c->fd);
            }
        }
        if (listen_fd_ >= 0) {
            close(listen_fd_);
        }
    }

    int run();

private:
    void fail(const std::string& what)
    {
        if (errors_.find(what) == std::string::npos) {
            errors_ += (errors_.empty() ? "" : "; ") + what;
        }
        stop_ = true;
    }

    void tune(int fd)
    {
        int one = 1;
        if (f_.nodelay) {
            setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof(one));
        }
        if (f_.sndbuf) {
            int v = static_cast<int>(f_.sndbuf);
            setsockopt(fd, SOL_SOCKET, SO_SNDBUF, &v, sizeof(v));
        }
        if (f_.rcvbuf) {
            int v = static_cast<int>(f_.rcvbuf);
            setsockopt(fd, SOL_SOCKET, SO_RCVBUF, &v, sizeof(v));
        }
    }

    void read_socket_sizes(int fd)
    {
        int rcv = 0, snd = 0;
        socklen_t l = sizeof(int);
        getsockopt(fd, SOL_SOCKET, SO_RCVBUF, &rcv, &l);
        getsockopt(fd, SOL_SOCKET, SO_SNDBUF, &snd, &l);
        acc_.set_socket(static_cast<uint64_t>(rcv) / 2, static_cast<uint64_t>(snd) / 2, 0);
    }

    frame make_frame(size_t len)
    {
        frame fr;
        if (!pool_.empty() && pool_.back().second >= len) {
            fr.mem = std::move(pool_.back().first);
            fr.cap = pool_.back().second;
            pool_.pop_back();
        } else {
            fr.mem.reset(new std::byte[len]);
            fr.cap = len;
        }
        fr.len = static_cast<uint32_t>(len);
        const uint32_t le = fr.len; // little endian hosts only (x86, arm64)
        std::memcpy(fr.hdr, &le, 4);
        return fr;
    }

    void queue_message(connection& c, frame&& fr) { c.tx.push_back(std::move(fr)); }

    void queue_report(connection& c, const bench::report& r)
    {
        frame fr = make_frame(bench::report_body_size);
        bench::put_report(std::span<std::byte>(fr.mem.get(), bench::report_body_size), r);
        fr.report = true;
        c.tx.push_back(std::move(fr));
    }

    // Writes up to one batch of frames; returns false when nothing could be written (the socket is full).
    bool write_some(connection& c)
    {
        if (c.tx.empty() || c.fd < 0) {
            return false;
        }
        iovec iov[1024];
        const size_t frames = std::min<size_t>(c.tx.size(), static_cast<size_t>(f_.batch));
        size_t n = 0;
        for (size_t i = 0; i < frames; i++) {
            frame& fr = c.tx[i];
            size_t off = i == 0 ? c.tx_off : 0;
            if (off < 4) {
                iov[n++] = { fr.hdr + off, 4 - off };
                off = 0;
            } else {
                off -= 4;
            }
            if (off < fr.len) {
                iov[n++] = { fr.mem.get() + off, fr.len - off };
            }
        }
        if (f_.cork) {
            int one = 1;
            setsockopt(c.fd, IPPROTO_TCP, TCP_CORK, &one, sizeof(one));
        }
        ssize_t w = writev(c.fd, iov, static_cast<int>(n));
        if (f_.cork) {
            int zero = 0;
            setsockopt(c.fd, IPPROTO_TCP, TCP_CORK, &zero, sizeof(zero));
        }
        if (w < 0) {
            if (errno != EAGAIN && errno != EINTR) {
                fail(std::string("writev: ") + strerror(errno));
            }
            return false;
        }
        acc_.io_send(1, 0);
        size_t left = static_cast<size_t>(w) + c.tx_off;
        while (!c.tx.empty() && left >= 4 + c.tx.front().len) {
            frame& fr = c.tx.front();
            left -= 4 + fr.len;
            if (fr.report) {
                acc_.wire_tx_report(4 + fr.len);
            } else {
                acc_.wire_tx_data(4 + fr.len);
            }
            if (pool_.size() < 4096) {
                pool_.emplace_back(std::move(fr.mem), fr.cap);
            }
            c.tx.pop_front();
        }
        c.tx_off = left;
        return true;
    }

    // Takes what has arrived on `c` (one read of at most --bufsize bytes).
    void read_some(connection& c)
    {
        ssize_t r = read(c.fd, rbuf_.get(), f_.bufsize);
        if (r < 0) {
            if (errno != EAGAIN && errno != EINTR) {
                fail(std::string("read: ") + strerror(errno));
            }
            return;
        }
        if (r == 0) {
            c.eof = true;
            return;
        }
        acc_.io_recv(1, 0);
        consume(c, rbuf_.get(), static_cast<size_t>(r));
    }

    void consume(connection& c, const std::byte* p, size_t n)
    {
        while (n > 0 && !stop_) {
            if (!c.in_body) {
                const size_t take = std::min<size_t>(4 - c.hdr_have, n);
                std::memcpy(c.hdr + c.hdr_have, p, take);
                c.hdr_have += take;
                p += take;
                n -= take;
                if (c.hdr_have < 4) {
                    return;
                }
                std::memcpy(&c.want, c.hdr, 4);
                c.hdr_have = 0;
                if (c.want == 0 || c.want > max_frame) {
                    acc_.wire_rx_malformed(4, c.want == 0);
                    fail("bad frame length " + std::to_string(c.want));
                    return;
                }
                c.in_body = true;
                c.body_have = 0;
            }
            if (c.body_have == 0 && n >= c.want) { // the whole message is in the read buffer
                deliver(c, std::span<const std::byte>(p, c.want));
                p += c.want;
                n -= c.want;
                c.in_body = false;
                continue;
            }
            if (c.msg_cap < c.want) {
                c.msg.reset(new std::byte[c.want]);
                c.msg_cap = c.want;
            }
            const size_t take = std::min<size_t>(c.want - c.body_have, n);
            std::memcpy(c.msg.get() + c.body_have, p, take);
            c.body_have += take;
            p += take;
            n -= take;
            if (c.body_have == c.want) {
                deliver(c, std::span<const std::byte>(c.msg.get(), c.want));
                c.in_body = false;
            }
        }
    }

    void deliver(connection& c, std::span<const std::byte> msg)
    {
        bench::report rep;
        if (bench::get_report(msg, rep)) {
            acc_.wire_rx_report(4 + msg.size());
            acc_.apply_report(rep, c.id);
            return;
        }
        acc_.wire_rx_data(4 + msg.size());
        auto r = acc_.received(c.id, msg);
        if (r.v != peer::verdict::ok && r.v != peer::verdict::control) {
            return;
        }
        c.peer_src = r.h.src;
        if (r.v == peer::verdict::control) {
            c.eos_seen = true;
            queue_report(c, acc_.make_report(r.h.src, 0));
            return;
        }
        if (r.h.k == payload::kind::response) {
            responder_src_ = r.h.src;
            if (open_ > 0) {
                open_--;
            } else {
                acc_.late_response();
            }
        } else if (r.h.k == payload::kind::request && o_.responder()) {
            acc_.spend_work();
            frame fr = make_frame(msg.size());
            acc_.build(
                std::span<std::byte>(fr.mem.get(), msg.size()), payload::kind::response, ++c.resp_seq, r.h.seq, r.h.send_ts);
            acc_.sent_response(msg.size());
            queue_message(c, std::move(fr));
        }
    }

    void tick() { acc_.tick(now_ns()); }

    // Waits up to `timeout_ms` for the connections; reads, writes and accepts what is ready.
    void service(int timeout_ms)
    {
        pollfd p[65];
        size_t n = 0;
        std::vector<connection*> who;
        if (listen_fd_ >= 0) {
            p[n++] = { listen_fd_, POLLIN, 0 };
            who.push_back(nullptr);
        }
        for (auto& c : conns_) {
            if (c->fd < 0 || n >= 65) {
                continue;
            }
            p[n++] = { c->fd, static_cast<short>(POLLIN | (c->tx.empty() ? 0 : POLLOUT)), 0 };
            who.push_back(c.get());
        }
        if (n == 0) {
            return;
        }
        if (poll(p, n, timeout_ms) <= 0) {
            return;
        }
        for (size_t i = 0; i < n && !stop_; i++) {
            if (who[i] == nullptr) {
                if (p[i].revents & POLLIN) {
                    accept_one();
                }
                continue;
            }
            connection& c = *who[i];
            if (p[i].revents & (POLLERR | POLLNVAL)) {
                c.eof = true;
                if (!(c.eos_seen || o_.sends())) {
                    fail("connection error");
                }
                continue;
            }
            if (p[i].revents & POLLOUT) {
                write_some(c);
            }
            if (p[i].revents & (POLLIN | POLLHUP)) {
                for (int k = 0; k < 8 && !c.eof && !stop_; k++) {
                    const uint64_t before = acc_.rx_messages();
                    read_some(c);
                    if (acc_.rx_messages() == before && c.hdr_have == 0 && !c.in_body) {
                        break;
                    }
                }
            }
            if (!c.tx.empty() && !stop_) {
                write_some(c); // answers and reports go out at once
            }
        }
    }

    void accept_one()
    {
        sockaddr_in a{};
        socklen_t l = sizeof(a);
        int fd = accept4(listen_fd_, reinterpret_cast<sockaddr*>(&a), &l, SOCK_NONBLOCK);
        if (fd < 0) {
            return;
        }
        tune(fd);
        read_socket_sizes(fd);
        auto c = std::make_unique<connection>();
        c->fd = fd;
        c->id = ++conn_id_;
        conns_.push_back(std::move(c));
    }

    int run_sender();
    int run_receiver();
    int end(bool drained);

    bench::options o_;
    tcp_flags f_;
    bench::account acc_;
    int listen_fd_ = -1;
    std::vector<std::unique_ptr<connection>> conns_;
    uint64_t conn_id_ = 0;
    std::unique_ptr<std::byte[]> rbuf_;
    std::vector<std::pair<std::unique_ptr<std::byte[]>, size_t>> pool_; // buffers of frames written, for the next ones
    bool stop_ = false;
    std::string errors_;
    uint32_t responder_src_ = 0;
    uint64_t open_ = 0; // requests sent and not answered (TCP answers in order and none is lost)
};

int tcp_baseline::end(bool drained)
{
    bench::finish_info fi;
    fi.drain_completed = drained && errors_.empty();
    fi.transport_quiet = errors_.empty();
    fi.errors = errors_;
    if (acc_.app_sent() > 0 && !acc_.report_applied()) {
        fi.outstanding_at_stop = acc_.app_sent();
    }
    fi.limit_reassembly_bytes = 0;
    char settings[200];
    snprintf(settings,
             sizeof(settings),
             "transport=tcp;bufsize=%llu;batch=%d;cork=%d;nodelay=%d;sndbuf=%llu;rcvbuf=%llu",
             static_cast<unsigned long long>(f_.bufsize),
             f_.batch,
             f_.cork,
             f_.nodelay,
             static_cast<unsigned long long>(f_.sndbuf),
             static_cast<unsigned long long>(f_.rcvbuf));
    fi.settings = settings;
    return acc_.finish(fi);
}

int tcp_baseline::run_sender()
{
    std::string host, port;
    bench::split_endpoint(o_.dest[0], host, port);
    sockaddr_in to = resolve(host, port);
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) {
        throw std::runtime_error(std::string("socket: ") + strerror(errno));
    }
    tune(fd);
    std::string lhost, lport;
    bench::split_endpoint(o_.listen, lhost, lport);
    sockaddr_in local = resolve(lhost, lport);
    if (bind(fd, reinterpret_cast<sockaddr*>(&local), sizeof(local)) != 0) {
        throw std::runtime_error("bind " + o_.listen + ": " + strerror(errno));
    }
    // the peer may still be starting
    int tries = 0;
    while (connect(fd, reinterpret_cast<sockaddr*>(&to), sizeof(to)) != 0) {
        if ((errno != ECONNREFUSED && errno != EINTR) || ++tries > 200) {
            throw std::runtime_error("connect " + o_.dest[0] + ": " + strerror(errno));
        }
        close(fd);
        fd = socket(AF_INET, SOCK_STREAM, 0);
        tune(fd);
        if (bind(fd, reinterpret_cast<sockaddr*>(&local), sizeof(local)) != 0) {
            throw std::runtime_error("bind " + o_.listen + ": " + strerror(errno));
        }
        usleep(25'000);
    }
    socklen_t l = sizeof(local);
    getsockname(fd, reinterpret_cast<sockaddr*>(&local), &l);
    int fl = fcntl(fd, F_GETFL);
    fcntl(fd, F_SETFL, fl | O_NONBLOCK);
    acc_.set_listen(endpoint_text(local));
    acc_.set_id(o_.id ? o_.id : ntohs(local.sin_port));
    read_socket_sizes(fd);
    auto c = std::make_unique<connection>();
    c->fd = fd;
    c->id = ++conn_id_;
    connection& conn = *c;
    conns_.push_back(std::move(c));

    const int64_t start = now_ns();
    acc_.begin();
    const uint64_t size = acc_.size();
    const bool reqresp = o_.requester();
    uint64_t seq = 0;
    const double interval_ns = o_.rate > 0 ? 1e9 / o_.rate : 0;
    int64_t next_due = start;
    while (!stop_ && !g_interrupted && !conn.eof) {
        const int64_t now = now_ns();
        tick();
        const bool gen_over =
            (o_.count > 0 && seq >= static_cast<uint64_t>(o_.count)) || (o_.duration_ns > 0 && now - start >= o_.duration_ns);
        if (gen_over) {
            break;
        }
        // fill a batch
        size_t added = 0;
        while (conn.tx.size() < static_cast<size_t>(f_.batch) && (!reqresp || open_ < o_.outstanding) && !stop_) {
            if (o_.count > 0 && seq >= static_cast<uint64_t>(o_.count)) {
                break;
            }
            if (interval_ns > 0 && now_ns() < next_due) {
                break;
            }
            frame fr = make_frame(size);
            const uint64_t id = ++seq;
            acc_.build(
                std::span<std::byte>(fr.mem.get(), size), reqresp ? payload::kind::request : payload::kind::data, id, 0, 0);
            acc_.sent_load(size, reqresp);
            acc_.progress_made(now);
            if (reqresp) {
                open_++;
            }
            queue_message(conn, std::move(fr));
            added++;
            if (interval_ns > 0) {
                next_due = start + static_cast<int64_t>(static_cast<double>(seq) * interval_ns);
            }
        }
        const bool more = !gen_over && (!reqresp || open_ < o_.outstanding);
        if (!conn.tx.empty() && (conn.tx.size() >= static_cast<size_t>(f_.batch) || !more || added == 0)) {
            write_some(conn);
        }
        // wait: for room to write, for answers, or for the next deadline
        int wait = 0;
        if (!conn.tx.empty()) {
            wait = 1;
        } else if (reqresp && open_ >= o_.outstanding) {
            wait = 5;
        } else if (interval_ns > 0 && now_ns() < next_due) {
            wait = static_cast<int>(std::max<int64_t>(0, (next_due - now_ns()) / 1'000'000));
        }
        if (reqresp || wait > 0 || !conn.tx.empty()) {
            service(wait);
        }
    }
    // drain: what is queued, the answers owed, the end marker, the reports
    const int64_t drain_end = now_ns() + o_.drain_timeout_ns;
    auto flush_all = [&] {
        while (!conn.tx.empty() && !stop_ && now_ns() < drain_end && !conn.eof) {
            service(1);
            write_some(conn);
        }
    };
    flush_all();
    acc_.generation_ended();
    while (reqresp && open_ > 0 && !stop_ && now_ns() < drain_end && !conn.eof && !g_interrupted) {
        tick();
        service(5);
    }
    {
        frame fr = make_frame(payload::header_size);
        acc_.build(std::span<std::byte>(fr.mem.get(), payload::header_size), payload::kind::eos, 0, acc_.load_sent(), 0);
        acc_.sent_eos();
        queue_message(conn, std::move(fr));
        if (reqresp && responder_src_ != 0) {
            queue_report(conn, acc_.make_report(responder_src_, 1)); // what the responder is owed: its responses
        }
    }
    flush_all();
    while (!stop_ && !acc_.report_applied() && !conn.eof && now_ns() < drain_end && !g_interrupted) {
        tick();
        service(5);
    }
    shutdown(conn.fd, SHUT_WR);
    return end(acc_.report_applied() && open_ == 0);
}

int tcp_baseline::run_receiver()
{
    std::string host, port;
    bench::split_endpoint(o_.listen, host, port);
    sockaddr_in local = resolve(host, port);
    listen_fd_ = socket(AF_INET, SOCK_STREAM | SOCK_NONBLOCK, 0);
    int one = 1;
    setsockopt(listen_fd_, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));
    tune(listen_fd_);
    if (bind(listen_fd_, reinterpret_cast<sockaddr*>(&local), sizeof(local)) != 0 || listen(listen_fd_, 128) != 0) {
        throw std::runtime_error("listen " + o_.listen + ": " + strerror(errno));
    }
    socklen_t l = sizeof(local);
    getsockname(listen_fd_, reinterpret_cast<sockaddr*>(&local), &l);
    acc_.set_listen(endpoint_text(local));
    acc_.set_id(o_.id ? o_.id : ntohs(local.sin_port));
    read_socket_sizes(listen_fd_);
    if (!o_.quiet) {
        printf("tcp_framed listening on %s\n", endpoint_text(local).c_str());
        fflush(stdout);
    }
    acc_.begin();
    const int64_t start = now_ns();
    int64_t done_at = 0;
    while (!stop_ && !g_interrupted) {
        tick();
        service(5);
        const int64_t t = now_ns();
        if (o_.duration_ns > 0 && t - start >= o_.duration_ns) {
            break;
        }
        if (o_.expect_sources > 0) {
            const bool all_closed =
                !conns_.empty() && std::all_of(conns_.begin(), conns_.end(), [](const auto& c) { return c->eof; });
            if (acc_.sources_complete() && all_closed) {
                break;
            }
            if (acc_.sources_complete() && done_at == 0) {
                done_at = t;
            }
            if (done_at > 0 && t - done_at > o_.drain_timeout_ns) {
                break; // the sender did not close
            }
            if (conns_.empty() && t - start > o_.drain_timeout_ns + o_.duration_ns) {
                break; // nobody came
            }
        }
    }
    for (auto& c : conns_) {
        while (!c->tx.empty() && write_some(*c)) {
        }
    }
    const bool drained = (o_.expect_sources == 0 || acc_.sources_complete()) && (acc_.app_sent() == 0 || acc_.report_applied());
    return end(drained);
}

int tcp_baseline::run()
{
    signal(SIGINT, on_signal);
    signal(SIGTERM, on_signal);
    signal(SIGPIPE, SIG_IGN);
    return o_.sends() ? run_sender() : run_receiver();
}

} // namespace

int main(int argc, char** argv)
{
    CLI::App app{ "tcp_framed: length-prefixed messages over TCP, one connection per pair, one-way or request/response" };
    bench::options o;
    o.tool = "tcp_framed";
    tcp_flags f;
    bench::add_common_options(app, o);
    app.add_option("--bufsize", f.bufsize, "Bytes of one read() (64 B to 128 KiB)")
        ->transform(CLI::AsSizeValue(false))
        ->capture_default_str();
    app.add_option("--batch", f.batch, "Frames per writev() call (1: one call per message)")->capture_default_str();
    app.add_flag("--cork", f.cork, "Wrap each batch in TCP_CORK");
    app.add_option("--nodelay", f.nodelay, "TCP_NODELAY")->capture_default_str();
    app.add_option("--sndbuf", f.sndbuf, "SO_SNDBUF requested (0: the kernel's)")->transform(CLI::AsSizeValue(false));
    app.add_option("--rcvbuf", f.rcvbuf, "SO_RCVBUF requested (0: the kernel's)")->transform(CLI::AsSizeValue(false));
    CLI11_PARSE(app, argc, argv);
    try {
        bench::finalize(o);
        tcp_baseline b(o, f);
        return b.run();
    } catch (const std::exception& e) {
        fprintf(stderr, "tcp_framed: %s\n", e.what());
        return 2;
    }
}
