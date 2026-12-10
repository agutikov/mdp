// The MDP use of the blockfile server, on the batch calls (mdp/batch.h): the requests are read as views where the library put
// them, the replies are written into slots where the library sends them from, and what is asked is done on the mapped file
// in between. server_simple.cc is the same server on receive() and send().
//
// What a request costs here: a write is one copy, from the view into the mapping; a read is one copy, from the mapping into
// the slot its reply is sent from. The library allocates and copies nothing else for the application. The server's memory is
// the library's: nothing is allocated for a request once the context has started.
#include "server.h"

#include "owner.h"
#include "protocol.h"
#include "run.h"

#include "mdp/batch.h"
#include "mdp/context.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstring>
#include <optional>
#include <unordered_map>
#include <vector>

namespace blockfile {

namespace {

using steady = std::chrono::steady_clock;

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
        const auto h = decode(m.payload);
        if (!h) {
            bad_++;
            return;
        }
        connection* owner = owned(m.peer, h->kind == type::info);
        switch (h->kind) {
            case type::info:
                if (owner != nullptr) {
                    header_only(*owner, { .kind = type::info_reply, .arg = file_.blocks() });
                } else {
                    refuse(m.peer, { .kind = type::info_reply, .result = status::not_owner });
                }
                break;
            case type::read:
                read(m, *h, owner);
                break;
            case type::write:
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
        if (owner_.taken() && connections_.empty()) {
            owner_.release();
        }
        // the refusals went by send(): what became of them is not looked at
        events_.clear();
        ctx_.poll_events(events_, 4096);
    }

    served counts() const { return { reads_, writes_, confirmations_, refused_, bad_, not_sent_ }; }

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
        if (!owner_.allows(info->address.address(), claim)) {
            return nullptr;
        }
        auto sender = ctx_.open_sender(peer);
        if (!sender) {
            return nullptr;
        }
        auto& c = connections_.emplace(peer, connection{ std::move(*sender), {}, 0, {} }).first->second;
        c.done.reserve(max_ids);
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

    void header_only(connection& c, const header& h)
    {
        if (mdp::send_slot* slot = next_slot(c)) {
            encode(slot->data, h);
            slot->size = header_bytes;
        }
    }

    void read(const mdp::received_view& m, const header& h, connection* owner)
    {
        if (owner == nullptr || h.arg >= file_.blocks()) {
            refused_++;
            refuse(m.peer,
                   { .kind = type::read_data,
                     .result = owner == nullptr ? status::not_owner : status::out_of_range,
                     .arg = m.id });
            return;
        }
        mdp::send_slot* slot = next_slot(*owner);
        if (slot == nullptr) {
            return;
        }
        // the block goes from the file into the slot, where the library sends it from
        encode(slot->data, { .kind = type::read_data, .arg = m.id });
        std::memcpy(slot->data + header_bytes, file_.block(h.arg).data(), block_bytes);
        slot->size = max_message;
        reads_++;
    }

    void write(const mdp::received_view& m, const header& h, connection* owner)
    {
        if (owner == nullptr || h.arg >= file_.blocks()) {
            refused_++;
            refuse_write(m.peer, m.id, owner == nullptr ? status::not_owner : status::out_of_range);
            return;
        }
        std::memcpy(file_.block(h.arg).data(), m.payload.data() + header_bytes, block_bytes);
        writes_++;
        owner->done.push_back(m.id);
        if (owner->done.size() == max_ids) {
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
            encode(slot->data, { .kind = type::written, .count = static_cast<uint16_t>(c.done.size()) });
            std::byte* at = slot->data + header_bytes;
            for (const uint64_t id : c.done) {
                store<uint64_t>(at, id);
                at += id_bytes;
            }
            slot->size = static_cast<uint32_t>(at - slot->data);
            confirmations_++;
        }
        c.done.clear();
    }

    // The rare replies, to a peer that does not own the file or for a request that cannot be served, go by send():
    // they need no connection of the owner, and the library copies them.
    void refuse(mdp::peer_id peer, const header& h)
    {
        std::array<std::byte, header_bytes> message{};
        encode(message.data(), h);
        send(peer, message);
    }

    // The refusal of a write is a `written` that names it and says why.
    void refuse_write(mdp::peer_id peer, uint64_t id, status result)
    {
        std::array<std::byte, header_bytes + id_bytes> message{};
        encode(message.data(), { .kind = type::written, .result = result, .count = 1 });
        store<uint64_t>(message.data() + header_bytes, id);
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
    std::unordered_map<mdp::peer_id, connection> connections_; // of the owner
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
    configure(cfg); // the block size, the largest message, the silence that frees the file
    mdp::context ctx(cfg);
    ctx.start();
    example::announce("blockfile server", ctx, ": " + std::to_string(file.blocks()) + " blocks");

    // The receiver of the context: one, for every connection. Views are taken from it and released to it, in that order.
    auto receiver = ctx.open_receiver();
    if (!receiver) {
        throw std::runtime_error("the context is stopping");
    }
    server srv(ctx, file);
    auto looked = steady::now();
    while (!example::interrupted() && !ctx.failed()) {
        // The requests that arrived, as views into the library's memory: nothing is copied or allocated for them.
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
    if (ctx.failed()) {
        throw std::runtime_error("the context failed");
    }
    return srv.counts();
}

} // namespace blockfile
