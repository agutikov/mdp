// The MDP use of the blockfile server on the calls of mdp/context.h: receive() hands the application each request in a buffer
// of its own, send() copies each reply out of a buffer of the application's. server.cc is the same server on the batch calls
// (mdp/batch.h), which read the requests where the library put them and write the replies where it sends them from.
//
// What a request costs here, besides the copies of the batch form: `receive()` allocates a buffer for every message and copies
// the payload into it, and `send()` copies every reply out of the application's buffer into the library's slot.
#include "server.h"

#include "owner.h"
#include "protocol.h"
#include "run.h"

#include "mdp/context.h"

#include <array>
#include <chrono>
#include <cstring>
#include <span>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <vector>

namespace blockfile {

namespace {

using steady = std::chrono::steady_clock;

class server
{
public:
    server(mdp::context& ctx, mapped_file& file) : ctx_(ctx), file_(file) {}

    // One message that was received: what it asks is done, and the reply is sent.
    void handle(const mdp::received_message& m)
    {
        const auto h = decode(m.payload.cspan());
        if (!h) {
            bad_++;
            return;
        }
        const bool mine = owns(m.peer, h->kind == type::info);
        switch (h->kind) {
            case type::info:
                send_header(m.peer,
                            { .kind = type::info_reply,
                              .result = mine ? status::ok : status::not_owner,
                              .arg = mine ? file_.blocks() : 0 });
                break;
            case type::read:
                read(m, *h, mine);
                break;
            case type::write:
                write(m, *h, mine);
                break;
            default:
                bad_++;
                break;
        }
    }

    // Sends the confirmations of the writes done, one message for many; once after each batch of messages received.
    void flush()
    {
        for (auto& [peer, done] : done_) {
            confirm(peer, done);
        }
    }

    // Forgets the connections that stopped answering; the file is free when none is left.
    void expire()
    {
        std::erase_if(done_, [this](const auto& entry) {
            const auto info = ctx_.peer(entry.first);
            return !info || !info->active;
        });
        if (owner_.taken() && done_.empty()) {
            owner_.release();
        }
        // what became of the replies is not looked at: the events are only drained
        events_.clear();
        ctx_.poll_events(events_, 4096);
    }

    served counts() const { return { reads_, writes_, confirmations_, refused_, bad_, not_sent_ }; }

private:
    // Whether `peer` is a connection of the client that owns the file; `claim`: a free file goes to it.
    bool owns(mdp::peer_id peer, bool claim)
    {
        if (done_.contains(peer)) {
            return true;
        }
        const auto info = ctx_.peer(peer);
        if (!info || !owner_.allows(info->address.address(), claim)) {
            return false;
        }
        done_[peer].reserve(max_ids);
        return true;
    }

    void read(const mdp::received_message& m, const header& h, bool mine)
    {
        if (!mine || h.arg >= file_.blocks()) {
            refused_++;
            send_header(m.peer,
                        { .kind = type::read_data, .result = mine ? status::out_of_range : status::not_owner, .arg = m.id });
            return;
        }
        // the reply is written in a buffer and send() copies it
        encode(reply_.data(), { .kind = type::read_data, .arg = m.id });
        std::memcpy(reply_.data() + header_bytes, file_.block(h.arg).data(), block_bytes);
        send(m.peer, reply_);
        reads_++;
    }

    void write(const mdp::received_message& m, const header& h, bool mine)
    {
        if (!mine || h.arg >= file_.blocks()) {
            refused_++;
            // the refusal of a write is a `written` that names it and says why
            std::array<std::byte, header_bytes + id_bytes> message{};
            encode(message.data(),
                   { .kind = type::written, .result = mine ? status::out_of_range : status::not_owner, .count = 1 });
            store<uint64_t>(message.data() + header_bytes, m.id);
            send(m.peer, message);
            return;
        }
        std::memcpy(file_.block(h.arg).data(), m.payload.data() + header_bytes, block_bytes);
        writes_++;
        auto& done = done_[m.peer];
        done.push_back(m.id);
        if (done.size() == max_ids) {
            confirm(m.peer, done);
        }
    }

    // One message for the writes done.
    void confirm(mdp::peer_id peer, std::vector<uint64_t>& done)
    {
        if (done.empty()) {
            return;
        }
        encode(confirmation_.data(), { .kind = type::written, .count = static_cast<uint16_t>(done.size()) });
        for (size_t i = 0; i < done.size(); i++) {
            store<uint64_t>(confirmation_.data() + header_bytes + i * id_bytes, done[i]);
        }
        send(peer, std::span(confirmation_).first(header_bytes + done.size() * id_bytes));
        confirmations_++;
        done.clear();
    }

    void send_header(mdp::peer_id peer, const header& h)
    {
        std::array<std::byte, header_bytes> message{};
        encode(message.data(), h);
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
    owner owner_;
    std::unordered_map<mdp::peer_id, std::vector<uint64_t>>
        done_; // of the owner's connections: ids of writes not yet confirmed
    std::array<std::byte, max_message> reply_{};
    std::array<std::byte, header_bytes + max_ids * id_bytes> confirmation_{};
    std::vector<mdp::event> events_;
    uint64_t reads_ = 0;
    uint64_t writes_ = 0;
    uint64_t confirmations_ = 0;
    uint64_t refused_ = 0;
    uint64_t bad_ = 0;
    uint64_t not_sent_ = 0;
};

} // namespace

served serve(mdp::config cfg, mapped_file& file)
{
    configure(cfg); // the block size, the largest message
    mdp::context ctx(cfg);
    ctx.start();
    example::announce("blockfile server", ctx, ": " + std::to_string(file.blocks()) + " blocks");

    server srv(ctx, file);
    std::vector<mdp::received_message> batch;
    auto looked = steady::now();
    while (!example::interrupted() && !ctx.failed()) {
        batch.clear();
        ctx.receive(batch, 256, std::chrono::milliseconds(100)); // each message owns its payload
        for (const mdp::received_message& m : batch) {
            srv.handle(m);
        }
        srv.flush();
        if (steady::now() - looked >= std::chrono::milliseconds(100)) {
            looked = steady::now();
            srv.expire();
        }
    }
    ctx.stop(std::chrono::milliseconds(500));
    if (ctx.failed()) {
        throw std::runtime_error("the context failed");
    }
    return srv.counts();
}

} // namespace blockfile
