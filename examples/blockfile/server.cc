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

#include "mdp/batch.h"
#include "mdp/context.h"

#include <algorithm>
#include <array>
#include <cerrno>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <optional>
#include <string>
#include <system_error>
#include <unordered_map>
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

// What the server keeps for one connection of the client that owns the file (a peer of the context).
struct connection
{
    mdp::batch_sender sender;        // the replies are written into its slots and committed in batches
    std::span<mdp::send_slot> slots; // claimed and not yet committed; the first `used` are written
    size_t used = 0;
    std::vector<uint64_t> done; // ids of the writes copied into the file and not yet confirmed
};

class server
{
public:
    server(mdp::context& ctx, mapped_file& file) : ctx_(ctx), file_(file) {}

    // The messages that were taken: each is read where the library put it, and what it asks is written where the
    // library sends from.
    void handle(const mdp::received_view& m)
    {
        const auto h = blockfile::decode(m.payload);
        if (!h) {
            bad_++;
            return;
        }
        connection* owner = owned(m.peer, h->kind == blockfile::type::info);
        switch (h->kind) {
            case blockfile::type::info:
                if (owner != nullptr) {
                    header_only(*owner, { .kind = blockfile::type::info_reply, .arg = file_.blocks() });
                } else {
                    refuse(m.peer, { .kind = blockfile::type::info_reply, .result = blockfile::status::not_owner });
                }
                break;
            case blockfile::type::read:
                read(m, *h, owner);
                break;
            case blockfile::type::write:
                write(m, *h, owner);
                break;
            default:
                bad_++;
                break;
        }
    }

    // Sends what the messages taken made: the confirmations of the writes done, one message for many writes, and the
    // replies written; reads how the replies ended. Once after each batch of messages taken, so that no timer is needed.
    void flush()
    {
        for (auto& [peer, c] : connections_) {
            confirm(c);
            commit(c);
            ended(c);
        }
    }

    // Forgets the connections that stopped answering; the file is free when none is left.
    void expire()
    {
        std::erase_if(connections_, [this](const auto& entry) {
            const auto info = ctx_.peer(entry.first);
            return !info || !info->active;
        });
        if (owner_ && connections_.empty()) {
            std::printf("released by %s\n", owner_->to_string().c_str());
            std::fflush(stdout);
            owner_.reset();
        }
        // the refusals went by send(): what became of them is not looked at
        events_.clear();
        ctx_.poll_events(events_, 4096);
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
    // Slots one claim() asks for. The replies of a connection go out each time this many are written, not only at the end
    // of a batch of requests, so that the library sends the first while the next are being written.
    static constexpr size_t slots_wanted = 16;

    // The connection of `peer` if it belongs to the client that owns the file, else nullptr; `claim`: a free file goes
    // to it.
    connection* owned(mdp::peer_id peer, bool claim)
    {
        if (const auto it = connections_.find(peer); it != connections_.end()) {
            return &it->second;
        }
        const auto info = ctx_.peer(peer);
        if (!info) {
            return nullptr;
        }
        const auto address = info->address.address();
        if (!owner_ && claim) {
            owner_ = address;
            std::printf("owned by %s\n", address.to_string().c_str());
            std::fflush(stdout);
        }
        if (owner_ != address) {
            return nullptr;
        }
        auto sender = ctx_.open_sender(peer);
        if (!sender) {
            return nullptr;
        }
        auto& c = connections_.emplace(peer, connection{ std::move(*sender), {}, 0, {} }).first->second;
        c.done.reserve(blockfile::max_ids);
        return &c;
    }

    // The next slot of the connection to write a message into, or nullptr when there is none.
    mdp::send_slot* next_slot(connection& c)
    {
        if (c.used == c.slots.size()) {
            commit(c); // the slots written go out; the claim after it also gives back those not yet used
            mdp::claim_result claim = c.sender.claim(slots_wanted);
            if (claim.status == mdp::send_status::queue_full) {
                ended(c); // room comes back with the outcomes read
                claim = c.sender.claim(slots_wanted);
            }
            if (claim.slots.empty()) {
                not_sent_++;
                return nullptr;
            }
            c.slots = claim.slots;
        }
        return &c.slots[c.used++];
    }

    void commit(connection& c)
    {
        if (c.used != 0) {
            const mdp::commit_result done = c.sender.commit(c.used);
            not_sent_ += c.used - done.count;
        }
        c.slots = {};
        c.used = 0;
    }

    // Reads the outcomes of what was committed: a reply that was not delivered is not sent.
    void ended(connection& c)
    {
        std::array<mdp::completion, 16> ranges{};
        for (size_t n = c.sender.completed(ranges); n != 0; n = c.sender.completed(ranges)) {
            for (size_t i = 0; i < n; i++) {
                not_sent_ += ranges[i].outcome == mdp::event_type::delivered ? 0 : ranges[i].count;
            }
        }
    }

    void header_only(connection& c, const blockfile::header& h)
    {
        if (mdp::send_slot* slot = next_slot(c)) {
            blockfile::encode(slot->data, h);
            slot->size = blockfile::header_bytes;
        }
    }

    void read(const mdp::received_view& m, const blockfile::header& h, connection* owner)
    {
        if (owner == nullptr || h.arg >= file_.blocks()) {
            refused_++;
            refuse(m.peer,
                   { .kind = blockfile::type::read_data,
                     .result = owner == nullptr ? blockfile::status::not_owner : blockfile::status::out_of_range,
                     .arg = m.id });
            return;
        }
        mdp::send_slot* slot = next_slot(*owner);
        if (slot == nullptr) {
            return;
        }
        // the block goes from the file into the slot, where the library sends it from
        blockfile::encode(slot->data, { .kind = blockfile::type::read_data, .arg = m.id });
        std::memcpy(slot->data + blockfile::header_bytes, file_.block(h.arg).data(), blockfile::block_bytes);
        slot->size = blockfile::max_message;
        reads_++;
    }

    void write(const mdp::received_view& m, const blockfile::header& h, connection* owner)
    {
        if (owner == nullptr || h.arg >= file_.blocks()) {
            refused_++;
            refuse_write(m.peer, m.id, owner == nullptr ? blockfile::status::not_owner : blockfile::status::out_of_range);
            return;
        }
        std::memcpy(file_.block(h.arg).data(), m.payload.data() + blockfile::header_bytes, blockfile::block_bytes);
        writes_++;
        owner->done.push_back(m.id);
        if (owner->done.size() == blockfile::max_ids) {
            confirm(*owner);
        }
    }

    // One message for the writes done.
    void confirm(connection& c)
    {
        if (c.done.empty()) {
            return;
        }
        if (mdp::send_slot* slot = next_slot(c)) {
            blockfile::encode(slot->data, { .kind = blockfile::type::written, .count = static_cast<uint16_t>(c.done.size()) });
            std::byte* at = slot->data + blockfile::header_bytes;
            for (const uint64_t id : c.done) {
                blockfile::store<uint64_t>(at, id);
                at += blockfile::id_bytes;
            }
            slot->size = static_cast<uint32_t>(at - slot->data);
            confirmations_++;
        }
        c.done.clear();
    }

    // The rare replies, to a peer that does not own the file or for a request that cannot be served, go by send():
    // they need no connection of the owner, and the library copies them.
    void refuse(mdp::peer_id peer, const blockfile::header& h)
    {
        std::array<std::byte, blockfile::header_bytes> message{};
        blockfile::encode(message.data(), h);
        send(peer, message);
    }

    // The refusal of a write is a `written` that names it and says why.
    void refuse_write(mdp::peer_id peer, uint64_t id, blockfile::status result)
    {
        std::array<std::byte, blockfile::header_bytes + blockfile::id_bytes> message{};
        blockfile::encode(message.data(), { .kind = blockfile::type::written, .result = result, .count = 1 });
        blockfile::store<uint64_t>(message.data() + blockfile::header_bytes, id);
        send(peer, message);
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
    std::optional<asio::ip::address> owner_;
    std::unordered_map<mdp::peer_id, connection> connections_; // of the owner
    std::vector<mdp::event> events_;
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

        auto receiver = ctx.open_receiver();
        if (!receiver) {
            return 1;
        }
        server srv(ctx, file);
        auto looked = steady::now();
        while (interrupted == 0 && !ctx.failed()) {
            const auto views = receiver->take(256, std::chrono::milliseconds(100));
            for (const mdp::received_view& m : views) {
                srv.handle(m);
            }
            receiver->release(views.size());
            srv.flush();
            if (steady::now() - looked >= std::chrono::milliseconds(100)) {
                looked = steady::now();
                srv.expire();
            }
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
