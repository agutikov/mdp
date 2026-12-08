// The batch calls (mdp/batch.h). A sender object works on its peer's record: slots, send queue, completion queue. The
// receiver object reads the delivery queue at the consumers' read position and pops what is released.

#include "mdp/batch.h"

#include "instance.h"
#include "mdp/config.h"
#include "mdp/context.h"
#include "mdp/messages.h"
#include "peer.h"
#include "pending_store.h"
#include "wake.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <utility>
#include <vector>

namespace mdp {

namespace {

// The messages the objects make room for when they are opened, at most; a configured bound above it grows as used.
constexpr size_t most_reserved = size_t{ 1 } << 20U;

} // namespace

struct batch_sender::state
{
    std::shared_ptr<context::impl> inst;
    std::shared_ptr<mdp_peer> peer; // after inst: the record goes first
    // The slots claimed and not committed are held[first ..], oldest first. Room for twice what can be held is made when
    // the sender is opened, so that the committed ones in front are moved out only once they are as many as those held:
    // no call allocates here, and a commit does not move what stays held.
    std::vector<send_slot> held;
    size_t first = 0;

    [[nodiscard]] std::span<send_slot> claimed() { return std::span(held).subspan(first); }

    state() = default;
    state(const state&) = delete;
    state& operator=(const state&) = delete;
    state(state&&) = delete;
    state& operator=(state&&) = delete;
    ~state()
    {
        if (peer) {
            peer->close_sender(claimed());
        }
    }

    // Why nothing new is taken for the peer; ok when it is.
    [[nodiscard]] send_status refusal() const
    {
        if (inst->stopping() || inst->closing.load(std::memory_order_acquire)) {
            return send_status::stopped;
        }
        return peer->blacklisted.load(std::memory_order_relaxed) ? send_status::peer_blacklisted : send_status::ok;
    }
};

batch_sender::batch_sender(std::unique_ptr<state> s) : state_(std::move(s)) {}
batch_sender::batch_sender(batch_sender&& other) noexcept = default;
batch_sender& batch_sender::operator=(batch_sender&& other) noexcept = default;
batch_sender::~batch_sender() = default;

claim_result batch_sender::claim(size_t want)
{
    state& s = *state_;
    claim_result r;
    r.status = s.refusal();
    if (r.status != send_status::ok) {
        return r;
    }
    if (s.claimed().size() < want) {
        if (s.first >= s.claimed().size()) {
            s.held.erase(s.held.begin(), s.held.begin() + static_cast<std::ptrdiff_t>(s.first));
            s.first = 0;
        }
        const send_status status = s.peer->claim(s.held, s.first, want, s.inst->cfg.max_enqueued_messages);
        if (status != send_status::ok && status != send_status::queue_full) {
            r.status = status;
            return r;
        }
        r.status = status;
    }
    r.slots = s.claimed().first(std::min(want, s.claimed().size()));
    return r;
}

commit_result batch_sender::commit(size_t n)
{
    state& s = *state_;
    commit_result r;
    n = std::min(n, s.claimed().size());
    if (n == 0) {
        return r;
    }
    r.status = s.refusal();
    if (r.status != send_status::ok) {
        return r;
    }
    r = s.peer->commit(s.claimed(), n, s.inst->cfg.block_size);
    if (r.count != 0) {
        s.first += r.count;
        s.inst->wake.notify();
    }
    return r;
}

size_t batch_sender::completed(std::span<completion> out, std::chrono::milliseconds timeout)
{
    state& s = *state_;
    mdp_peer& p = *s.peer;
    if (out.empty()) {
        return 0;
    }
    if (timeout.count() > 0 && p.completions.empty() && p.committed != p.reported) {
        std::unique_lock<std::mutex> lock(p.done.mutex, std::defer_lock);
        wait_for_work(s.inst->cfg, p.done, lock, timeout, [&] { return !p.completions.empty() || s.inst->stopping(); });
    }
    size_t n = 0;
    while (n < out.size()) {
        const completion* c = p.completions.front();
        if (c == nullptr) {
            break;
        }
        out[n++] = *c;
        p.reported += c->count;
        p.completions.pop();
    }
    return n;
}

size_t batch_sender::capacity() const
{
    return state_->inst->cfg.block_size;
}

peer_id batch_sender::peer() const
{
    return state_->peer->id;
}

struct batch_receiver::state
{
    std::shared_ptr<context::impl> inst;
    std::vector<received_view> views; // of the last take()
    size_t held = 0;                  // views taken and not released

    state() = default;
    state(const state&) = delete;
    state& operator=(const state&) = delete;
    state(state&&) = delete;
    state& operator=(state&&) = delete;
    ~state()
    {
        if (inst) {
            release(held);
            std::scoped_lock lock(inst->rx.mutex);
            inst->receiver_open = false;
        }
    }

    size_t release(size_t n)
    {
        n = std::min(n, held);
        size_t popped = 0;
        {
            std::scoped_lock lock(inst->rx.mutex);
            context::impl::peer_run last;
            // Everything done with at the front is popped as it appears, so the front is the oldest view held.
            for (size_t i = 0; i < n; i++) {
                inst->delivery.front()->done = true;
                popped += inst->pop_done(last);
            }
            last.end();
        }
        held -= n;
        inst->popped_down(popped);
        return n;
    }
};

batch_receiver::batch_receiver(std::unique_ptr<state> s) : state_(std::move(s)) {}
batch_receiver::batch_receiver(batch_receiver&& other) noexcept = default;
batch_receiver& batch_receiver::operator=(batch_receiver&& other) noexcept = default;
batch_receiver::~batch_receiver() = default;

std::span<const received_view> batch_receiver::take(size_t max, std::chrono::milliseconds timeout)
{
    state& s = *state_;
    s.views.clear();
    {
        context::impl& in = *s.inst;
        std::unique_lock<std::mutex> lock(in.rx.mutex, std::defer_lock);
        wait_for_work(in.cfg, in.rx, lock, timeout, [&] { return in.delivery.unpassed() != 0 || in.stopping(); });
        const time_point now = in.stamp_received ? std::chrono::steady_clock::now() : time_point{};
        while (s.views.size() < max) {
            const rx_entry* e = in.delivery.peek();
            if (e == nullptr) {
                break;
            }
            // A message of one datagram is read where it is; a reassembled one in its buffer, which the entry keeps.
            const std::span<const std::byte> payload =
                e->data != nullptr ? std::span<const std::byte>(e->data, e->size) : e->whole.cspan();
            s.views.push_back({ .peer = e->peer->id, .id = e->id, .payload = payload });
            in.hand_out(*e, payload.size(), now);
            in.delivery.pass();
        }
        s.held += s.views.size();
        if (!s.views.empty() && in.delivery.unpassed() == 0) {
            in.rx_drained_cv.notify_all();
        }
    }
    return s.views;
}

size_t batch_receiver::release(size_t n)
{
    return state_->release(n);
}

size_t batch_receiver::held() const
{
    return state_->held;
}

std::optional<batch_sender> context::open_sender(peer_id peer)
{
    const std::shared_ptr<mdp_peer> record = impl_->peers.get_peer_by_id(peer);
    if (!record) {
        return std::nullopt;
    }
    auto s = std::make_unique<batch_sender::state>();
    s->inst = impl_;
    s->held.reserve(2 * std::min(impl_->cfg.max_enqueued_messages, most_reserved));
    {
        std::scoped_lock lock(record->mtx);
        if (record->evicted || record->sender_open) {
            return std::nullopt;
        }
        record->sender_open = true;
    }
    s->peer = record;
    return batch_sender(std::move(s));
}

std::optional<batch_receiver> context::open_receiver()
{
    auto s = std::make_unique<batch_receiver::state>();
    s->views.reserve(std::min(impl_->cfg.max_rx_queue, most_reserved));
    {
        std::scoped_lock lock(impl_->rx.mutex);
        if (impl_->receiver_open) {
            return std::nullopt;
        }
        impl_->receiver_open = true;
    }
    s->inst = impl_;
    return batch_receiver(std::move(s));
}

} // namespace mdp
