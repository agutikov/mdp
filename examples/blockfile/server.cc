// The server of the blockfile example: maps one file and serves 4 KiB reads and writes of it to one client (see
// protocol.h and ../README.md).
//
//   blockfile_server <ip> <port> <file> [--size BYTES[K|M|G]] [--release-after SECONDS]
//
// --size creates the file with that size (a multiple of 4096); an existing file must already have it. Without it the
// file must exist. The first address that asks for the file owns it; any number of its ports are connections of that one
// client. It is released when all of them have been silent for --release-after (default 3 s). Runs until SIGINT or
// SIGTERM, then prints what it served.
#include "protocol.h"

#include "mdp/context.h"

#include <algorithm>
#include <cerrno>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <system_error>
#include <vector>

#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

namespace {

using steady = std::chrono::steady_clock;

volatile std::sig_atomic_t interrupted = 0;

void on_signal(int /*signal*/)
{
    interrupted = 1;
}

[[noreturn]] void fail(const std::string& what)
{
    throw std::system_error(errno, std::generic_category(), what);
}

// A file of whole blocks, mapped shared.
class mapped_file
{
public:
    mapped_file(const std::string& path, std::optional<size_t> create_size)
    {
        const int fd = ::open(path.c_str(), O_RDWR | O_CLOEXEC | (create_size ? O_CREAT : 0), 0644);
        if (fd < 0) {
            fail("open " + path);
        }
        struct stat st = {};
        if (::fstat(fd, &st) != 0) {
            fail("stat " + path);
        }
        size_ = static_cast<size_t>(st.st_size);
        if (create_size && size_ == 0) {
            // reserve the space now: a full file system is an error here, not a SIGBUS at a later write
            const int error = ::posix_fallocate(fd, 0, static_cast<off_t>(*create_size));
            if (error != 0) {
                throw std::system_error(error, std::generic_category(), "allocate " + path);
            }
            size_ = *create_size;
        }
        if (create_size && size_ != *create_size) {
            throw std::runtime_error(path + " exists with another size; it is left as it is");
        }
        if (size_ == 0 || size_ % blockfile::block_bytes != 0) {
            throw std::runtime_error(path + ": the size must be a positive multiple of 4096");
        }
        void* map = ::mmap(nullptr, size_, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
        if (map == MAP_FAILED) {
            fail("mmap " + path);
        }
        data_ = static_cast<std::byte*>(map);
        ::close(fd);
    }
    mapped_file(const mapped_file&) = delete;
    mapped_file& operator=(const mapped_file&) = delete;
    ~mapped_file() { ::munmap(data_, size_); }

    uint64_t blocks() const { return size_ / blockfile::block_bytes; }
    std::span<std::byte> block(uint64_t n) { return { data_ + n * blockfile::block_bytes, blockfile::block_bytes }; }

private:
    std::byte* data_ = nullptr;
    size_t size_ = 0;
};

class server
{
public:
    server(mdp::context& ctx, mapped_file& file) : ctx_(ctx), file_(file) {}

    void handle(const mdp::received_message& m)
    {
        const auto h = blockfile::decode(m.payload.cspan());
        if (!h) {
            bad_++;
            return;
        }
        const bool owned = owns(m.peer, h->kind == blockfile::type::info);
        switch (h->kind) {
            case blockfile::type::info:
                reply(m.peer,
                      { .kind = blockfile::type::info_reply,
                        .result = owned ? blockfile::status::ok : blockfile::status::not_owner,
                        .arg = file_.blocks() });
                break;
            case blockfile::type::read:
                read(m, *h, owned);
                break;
            case blockfile::type::write:
                write(m, *h, owned);
                break;
            default:
                bad_++;
                break;
        }
    }

    // Sends the confirmations of the writes done since the last call: once after each batch of received messages, so
    // that one message confirms many writes without any timer.
    void flush()
    {
        for (auto& [peer, ids] : done_) {
            confirm(peer, ids, blockfile::status::ok);
            ids.clear();
        }
    }

    // Forgets the connections that stopped answering; the file is free when none is left.
    void expire()
    {
        std::erase_if(connections_, [this](mdp::peer_id peer) {
            const auto info = ctx_.peer(peer);
            return !info || !info->active;
        });
        if (owner_ && connections_.empty()) {
            std::printf("released by %s\n", owner_->to_string().c_str());
            std::fflush(stdout);
            owner_.reset();
        }
    }

    void report() const
    {
        std::printf("served %llu reads, %llu writes in %llu confirmations; refused %llu; malformed %llu; not sent %llu\n",
                    static_cast<unsigned long long>(reads_),
                    static_cast<unsigned long long>(writes_),
                    static_cast<unsigned long long>(confirmations_),
                    static_cast<unsigned long long>(refused_),
                    static_cast<unsigned long long>(bad_),
                    static_cast<unsigned long long>(not_sent_));
    }

private:
    // Whether `peer` belongs to the client that owns the file; `claim`: a free file goes to it.
    bool owns(mdp::peer_id peer, bool claim)
    {
        if (connections_.contains(peer)) {
            return true;
        }
        const auto info = ctx_.peer(peer);
        if (!info) {
            return false;
        }
        const auto address = info->address.address();
        if (!owner_ && claim) {
            owner_ = address;
            std::printf("owned by %s\n", address.to_string().c_str());
            std::fflush(stdout);
        }
        if (owner_ != address) {
            return false;
        }
        connections_.insert(peer);
        return true;
    }

    void read(const mdp::received_message& m, const blockfile::header& h, bool owned)
    {
        blockfile::header answer{ .kind = blockfile::type::read_data, .arg = m.id };
        if (!owned) {
            answer.result = blockfile::status::not_owner;
        } else if (h.arg >= file_.blocks()) {
            answer.result = blockfile::status::out_of_range;
        }
        if (answer.result != blockfile::status::ok) {
            refused_++;
            reply(m.peer, answer);
            return;
        }
        blockfile::encode(out_.data(), answer);
        std::ranges::copy(file_.block(h.arg), out_.span().begin() + blockfile::header_bytes);
        send(m.peer, out_.cspan());
        reads_++;
    }

    void write(const mdp::received_message& m, const blockfile::header& h, bool owned)
    {
        if (!owned || h.arg >= file_.blocks()) {
            refused_++;
            const uint64_t id = m.id;
            confirm(m.peer, { id }, owned ? blockfile::status::out_of_range : blockfile::status::not_owner);
            return;
        }
        std::ranges::copy(m.payload.cspan().subspan(blockfile::header_bytes), file_.block(h.arg).begin());
        writes_++;
        auto& ids = done_[m.peer];
        ids.push_back(m.id);
        if (ids.size() == blockfile::max_ids) {
            confirm(m.peer, ids, blockfile::status::ok);
            ids.clear();
        }
    }

    void confirm(mdp::peer_id peer, const std::vector<uint64_t>& ids, blockfile::status result)
    {
        if (ids.empty()) {
            return;
        }
        blockfile::encode(out_.data(),
                          { .kind = blockfile::type::written, .result = result, .count = static_cast<uint16_t>(ids.size()) });
        size_t at = blockfile::header_bytes;
        for (const uint64_t id : ids) {
            blockfile::store<uint64_t>(out_.data() + at, id);
            at += blockfile::id_bytes;
        }
        send(peer, out_.cspan().first(at));
        confirmations_ += result == blockfile::status::ok ? 1 : 0;
    }

    void reply(mdp::peer_id peer, const blockfile::header& h)
    {
        blockfile::encode(out_.data(), h);
        send(peer, out_.cspan().first(blockfile::header_bytes));
    }

    void send(mdp::peer_id peer, std::span<const std::byte> message)
    {
        // send() copies the message; the buffer is free again when it returns
        if (ctx_.send(peer, message).status != mdp::send_status::ok) {
            not_sent_++;
        }
    }

    mdp::context& ctx_;
    mapped_file& file_;
    mdp::buffer out_{ blockfile::max_message };
    std::optional<asio::ip::address> owner_;
    std::set<mdp::peer_id> connections_; // of the owner
    std::map<mdp::peer_id, std::vector<uint64_t>> done_;
    uint64_t reads_ = 0;
    uint64_t writes_ = 0;
    uint64_t confirmations_ = 0;
    uint64_t refused_ = 0;
    uint64_t bad_ = 0;
    uint64_t not_sent_ = 0;
};

size_t parse_size(const std::string& text)
{
    size_t end = 0;
    size_t value = std::stoull(text, &end);
    const std::string unit = text.substr(end);
    if (unit == "K") {
        value <<= 10U;
    } else if (unit == "M") {
        value <<= 20U;
    } else if (unit == "G") {
        value <<= 30U;
    } else if (!unit.empty()) {
        throw std::invalid_argument("not a size: " + text);
    }
    return value;
}

int usage(const char* program)
{
    std::fprintf(stderr, "usage: %s <ip> <port> <file> [--size BYTES[K|M|G]] [--release-after SECONDS]\n", program);
    return 2;
}

} // namespace

int main(int argc, char* argv[])
{
    if (argc < 4) {
        return usage(argv[0]);
    }
    try {
        std::optional<size_t> size;
        mdp::config cfg;
        blockfile::configure(cfg);
        for (int i = 4; i < argc; i += 2) {
            const std::string flag = argv[i];
            if (i + 1 >= argc) {
                return usage(argv[0]);
            }
            if (flag == "--size") {
                size = parse_size(argv[i + 1]);
            } else if (flag == "--release-after") {
                cfg.peer_heartbeat_timeout = std::chrono::seconds(std::stoul(argv[i + 1]));
            } else {
                return usage(argv[0]);
            }
        }
        mapped_file file(argv[3], size);
        cfg.listen = mdp::resolve(argv[1], argv[2]);
        mdp::context ctx(cfg);
        std::signal(SIGINT, on_signal);
        std::signal(SIGTERM, on_signal);
        ctx.start();
        std::printf("blockfile server on %s: %llu blocks\n",
                    mdp::to_string(ctx.local_endpoint()).c_str(),
                    static_cast<unsigned long long>(file.blocks()));
        std::fflush(stdout);

        server srv(ctx, file);
        std::vector<mdp::received_message> batch;
        std::vector<mdp::event> events;
        auto looked = steady::now();
        while (interrupted == 0 && !ctx.failed()) {
            batch.clear();
            ctx.receive(batch, 256, std::chrono::milliseconds(100));
            for (const auto& m : batch) {
                srv.handle(m);
            }
            srv.flush();
            if (steady::now() - looked >= std::chrono::milliseconds(100)) {
                looked = steady::now();
                srv.expire();
            }
            // what became of the replies is not looked at: a client that misses one counts its request as unanswered
            events.clear();
            ctx.poll_events(events, 4096);
        }
        ctx.stop(std::chrono::milliseconds(500));
        srv.report();
        return ctx.failed() ? 1 : 0;
    } catch (const mdp::mtu_error& e) {
        std::fprintf(
            stderr, "blockfile_server: %s\nblockfile needs an MTU of at least 8240 (loopback, jumbo frames)\n", e.what());
        return 1;
    } catch (const std::exception& e) {
        std::fprintf(stderr, "blockfile_server: %s\n", e.what());
        return 1;
    }
}
