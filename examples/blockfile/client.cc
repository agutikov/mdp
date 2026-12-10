// The MDP use of the blockfile client, on the batch calls (mdp/batch.h): the requests are written into slots where the library
// sends them from and committed in a batch, the replies are read as views where the library put them, and how each request
// ended is read from completed(). The size of the file is asked once with send() and receive().
//
// What a request costs here: a write's block is filled in the slot, a read's reply is checked where it lies in the library's
// memory; nothing is copied or allocated for an operation once the context has started. The requests wait in a ring indexed by
// the id the library gave them (outstanding.h) and the latencies are counted in bins (latencies.h).
#include "client.h"

#include "pattern.h"
#include "protocol.h"

#include "mdp/batch.h"
#include "mdp/context.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <random>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

namespace blockfile {

namespace {

class connection
{
public:
    connection(const load_options& opt, unsigned index) : opt_(opt), random_(opt.seed + index), waiting_(opt.depth)
    {
        staged_.reserve(opt.depth);
    }

    void run(mdp::config cfg, std::latch& ready, result& out)
    {
        bool counted = false;
        try {
            configure(cfg); // the block size, the largest message
            cfg.listen = mdp::resolve(opt_.local, "0");
            cfg.on_peer_restarted = [this](mdp::peer_id, const mdp::endpoint&) { server_restarted_ = true; };
            mdp::context ctx(cfg);
            ctx.start();
            const mdp::peer_id server = ctx.connect(mdp::resolve(opt_.ip, opt_.port));
            out.file_blocks = ask_size(ctx, server);
            counted = true;
            ready.arrive_and_wait(); // the load of all connections starts together
            load(ctx, server, out);
            ctx.stop(std::chrono::milliseconds(1000));
        } catch (const std::exception& e) {
            out.error = e.what();
            if (dynamic_cast<const mdp::mtu_error*>(&e) != nullptr) {
                out.error += std::string("; ") + mtu_hint;
            }
            if (!counted) {
                ready.count_down();
            }
        }
    }

private:
    // The size of the file, asked once with the single calls: the load that follows uses the batch calls.
    uint64_t ask_size(mdp::context& ctx, mdp::peer_id server)
    {
        std::array<std::byte, header_bytes> message{};
        encode(message.data(), { .kind = type::info });
        if (const auto sent = ctx.send(server, message); sent.status != mdp::send_status::ok) {
            throw std::runtime_error(std::string("send: ") + mdp::to_string(sent.status));
        }
        std::vector<mdp::received_message> batch;
        const auto deadline = steady::now() + std::chrono::seconds(5);
        while (steady::now() < deadline && !ctx.failed()) {
            batch.clear();
            ctx.receive(batch, 1, std::chrono::milliseconds(100));
            for (const auto& m : batch) {
                const auto h = decode(m.payload.cspan());
                if (h && h->kind == type::info_reply) {
                    if (h->result != status::ok) {
                        throw std::runtime_error("the file belongs to another client");
                    }
                    return h->arg;
                }
            }
        }
        throw std::runtime_error("no answer from the server");
    }

    // Writes `want` requests into the slots the library sends from, and sends them with one call.
    void issue(mdp::batch_sender& sender, size_t want, uint64_t span, steady::time_point now)
    {
        const mdp::claim_result claim = sender.claim(want);
        if (claim.slots.empty()) {
            if (claim.status != mdp::send_status::queue_full) { // else: room comes back with the outcomes read
                throw std::runtime_error(std::string("claim: ") + mdp::to_string(claim.status));
            }
            return;
        }
        staged_.clear();
        for (mdp::send_slot& slot : claim.slots) {
            const bool read = random_() % 100 < opt_.read_percent;
            const uint64_t block = random_() % span;
            encode(slot.data, { .kind = read ? type::read : type::write, .arg = block });
            slot.size = header_bytes;
            if (!read) {
                fill(slot.data + header_bytes, pattern(block));
                slot.size = max_message;
            }
            staged_.push_back({ .read = read, .block = block, .sent = now });
        }
        const mdp::commit_result done = sender.commit(claim.slots.size());
        if (done.count != claim.slots.size()) {
            throw std::runtime_error(std::string("commit: ") + mdp::to_string(done.status));
        }
        for (size_t i = 0; i < staged_.size(); i++) {
            waiting_.add(done.first + i, staged_[i]);
        }
        issued_ += done.count;
    }

    // A reply: the request it answers is done.
    void complete(mdp::msg_id id, status status, std::span<const std::byte> data, steady::time_point now, result& out)
    {
        const outstanding::operation* op = waiting_.remove(id);
        if (op == nullptr) {
            return;
        }
        const auto us = static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::microseconds>(now - op->sent).count());
        if (status != status::ok) {
            out.error_replies++;
        } else if (op->read) {
            out.reads.record(us);
            if (opt_.check) {
                check(op->block, data, out);
            }
        } else {
            out.writes.record(us);
        }
        out.ended = now;
    }

    static void check(uint64_t block, std::span<const std::byte> data, result& out)
    {
        bool zeros = false;
        if (!plausible(block, data, zeros)) {
            out.wrong++;
        } else if (zeros) {
            out.never_written++;
        }
    }

    void examine(const mdp::received_view& m, steady::time_point now, result& out)
    {
        const auto h = decode(m.payload);
        if (!h) {
            return;
        }
        if (h->kind == type::read_data) {
            complete(h->arg, h->result, m.payload.subspan(header_bytes), now, out);
        } else if (h->kind == type::written) {
            out.confirmations += h->result == status::ok ? 1 : 0;
            for (size_t i = 0; i < h->count; i++) {
                const size_t at = header_bytes + i * id_bytes;
                complete(blockfile::load<uint64_t>(m.payload.data() + at), h->result, {}, now, out);
            }
        }
    }

    // Reads how the requests ended: one that was not delivered will not be answered.
    void ended(mdp::batch_sender& sender, result& out)
    {
        std::array<mdp::completion, 16> ranges{};
        for (size_t n = sender.completed(ranges); n != 0; n = sender.completed(ranges)) {
            for (size_t i = 0; i < n; i++) {
                for (uint32_t k = 0; k < ranges[i].count && ranges[i].outcome != mdp::event_type::delivered; k++) {
                    out.unanswered += waiting_.remove(ranges[i].first + k) != nullptr ? 1 : 0;
                }
            }
        }
    }

    void load(mdp::context& ctx, mdp::peer_id server, result& out)
    {
        auto sender = ctx.open_sender(server);
        auto receiver = ctx.open_receiver();
        if (!sender || !receiver) {
            throw std::runtime_error("the context is stopping");
        }
        const uint64_t span = opt_.span != 0 ? opt_.span : out.file_blocks;
        out.started = out.ended = steady::now();
        const auto deadline = out.started + std::chrono::seconds(opt_.seconds);
        auto progress = out.started;
        auto looked = out.started;
        bool alive = true;
        while (true) {
            auto now = steady::now(); // one reading of the clock for every request and reply of a round
            const bool more = opt_.ops != 0 ? issued_ < opt_.ops : now < deadline;
            if (!more && waiting_.size() == 0) {
                return;
            }
            if (more) {
                size_t want = std::min<size_t>(opt_.depth - waiting_.size(), waiting_.room());
                if (opt_.ops != 0) {
                    want = std::min<size_t>(want, opt_.ops - issued_);
                }
                if (want != 0) {
                    issue(*sender, want, span, now);
                }
            }
            const auto views = receiver->take(256, std::chrono::milliseconds(10));
            now = steady::now();
            for (const mdp::received_view& m : views) {
                examine(m, now, out);
            }
            receiver->release(views.size());
            ended(*sender, out);
            if (!views.empty()) {
                progress = now;
            }
            if (now - looked >= std::chrono::milliseconds(100)) { // the peer's record is not asked for after every call
                looked = now;
                const auto info = ctx.peer(server);
                alive = info && info->active;
            }
            if (ctx.failed() || server_restarted_ || !alive || now - progress > std::chrono::seconds(10)) {
                out.unanswered += waiting_.size();
                throw std::runtime_error(server_restarted_ ? "the server restarted" : "the server stopped answering");
            }
        }
    }

    const load_options& opt_;
    std::mt19937_64 random_;
    std::atomic<bool> server_restarted_{ false };
    outstanding waiting_;
    std::vector<outstanding::operation> staged_; // the requests of the slots being written
    uint64_t issued_ = 0;
};

} // namespace

void run_connection(mdp::config cfg, const load_options& opt, unsigned index, std::latch& ready, result& out)
{
    connection c(opt, index);
    c.run(std::move(cfg), ready, out);
}

} // namespace blockfile
