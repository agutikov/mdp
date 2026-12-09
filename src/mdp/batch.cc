// The batch calls (mdp/batch.h). A sender object works on its peer's record: slots, send queue, completion queue. The
// receiver object reads the delivery queue at the consumers' read position and pops what is released.

#include "mdp/batch.h"

#include "block_list.h"
#include "instance.h"
#include "mdp/config.h"
#include "mdp/context.h"
#include "mdp/messages.h"
#include "mutation.h" // NOLINT(misc-include-cleaner): used inside #ifdef MDP_MUTATIONS
#include "payload_copy.h"
#include "peer.h"
#include "pending_store.h"
#include "stat_counters.h"
#include "wake.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstring>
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
// The blocks of messages of several blocks that the views of one take() may list, at most.
constexpr size_t most_blocks_viewed = size_t{ 1 } << 17U;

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

claim_message_result batch_sender::claim_message(uint64_t bytes)
{
    const state& s = *state_;
    claim_message_result r;
    const config& cfg = s.inst->cfg;
    r.status = s.refusal();
    if (r.status != send_status::ok) {
        return r;
    }
    if (bytes == 0) {
        r.status = send_status::empty_message;
        return r;
    }
    if (bytes > s.inst->plan.max_send_message_size) {
        r.status = send_status::message_too_large;
        return r;
    }
    message_claim c;
    if (bytes <= cfg.block_size) { // one datagram: a slot, as claim() has it
        std::byte* slot = nullptr;
        r.status = s.peer->claim_message(&slot, cfg.max_enqueued_messages);
        if (r.status != send_status::ok) {
            return r;
        }
        c.slot_ = slot;
        c.one_ = { .data = slot, .size = static_cast<uint32_t>(bytes) };
        c.spans_ = std::span<const block_span>(&c.one_, 1);
    } else {
        std::shared_ptr<block_list> list;
        if (block_list::make(list, s.inst->mem.send_blocks, s.inst->mem.large, s.peer->memory.index(), bytes, true, s.peer) !=
            block_list::made::ok) {
            add_unlocked(s.inst->ctrs.messages_refused_memory);
            r.status = send_status::queue_full;
            return r;
        }
        r.status = s.peer->claim_message(nullptr, cfg.max_enqueued_messages);
        if (r.status != send_status::ok) {
            return r; // the list is destroyed: its blocks go back
        }
        c.spans_ = list->spans();
        c.list_ = std::move(list);
    }
    c.instance_ = s.inst;
    c.peer_ = s.peer;
    c.size_ = bytes;
    r.claim = std::move(c);
    return r;
}

commit_result batch_sender::commit_message(message_claim& c, uint64_t bytes)
{
    const state& s = *state_;
    commit_result r;
    if (!c || c.peer_ != s.peer) { // empty, or the claim of another sender
        r.status = send_status::empty_message;
        return r;
    }
    r.status = s.refusal();
    if (r.status != send_status::ok) {
        return r;
    }
    const uint64_t n = bytes == 0 ? c.size_ : bytes;
    if (n > c.size_) {
        r.status = send_status::message_too_large;
        return r;
    }
    const size_t capacity = s.inst->cfg.block_size;
    if (c.list_ && n > capacity) {
#ifdef MDP_MUTATIONS
        if (mutation::active("copy_on_commit")) { // the blocks are copied once more on the way out
            const auto* list = static_cast<const block_list*>(c.list_.get());
            std::vector<std::byte> again(n);
            size_t at = 0;
            for (size_t b = 0; at < n; b++) {
                const size_t length = std::min<size_t>(capacity, n - at);
                copy_payload_shared(
                    s.peer->copied_in_blocks, std::span<const std::byte>(list->block(b), length), again.data() + at);
                at += length;
            }
            asm volatile("" : : "r"(again.data()) : "memory");
        }
#endif
        r = s.peer->commit_blocks(std::static_pointer_cast<block_list>(c.list_), n);
    } else {
        // One datagram goes from a slot. A claim of several blocks committed for no more than one: the bytes are copied into
        // a slot, the one copy this interface makes (counted), and the blocks go back.
        std::byte* slot = c.slot_;
        if (c.list_) {
            {
                std::scoped_lock lock(s.peer->mtx);
                slot = s.peer->slots.take();
            }
            if (slot == nullptr) {
                r.status = send_status::queue_full;
                return r;
            }
            copy_payload_shared(s.peer->copied_in_blocks,
                                std::span<const std::byte>(static_cast<block_list*>(c.list_.get())->block(0), n),
                                slot);
        }
        const send_slot one{ .data = slot, .size = static_cast<uint32_t>(n) };
        r = s.peer->commit(std::span<const send_slot>(&one, 1), 1, capacity);
        if (r.count == 0) {
            if (c.list_) {
                std::scoped_lock lock(s.peer->mtx);
                s.peer->slots.put_back(slot);
            }
            return r;
        }
    }
    if (r.count != 0) {
        s.inst->wake.notify();
        c.list_.reset();
        c.slot_ = nullptr;
        c.peer_.reset(); // committed: nothing is held
        c.instance_.reset();
        c.spans_ = {};
        c.size_ = 0;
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
    // The blocks of the views held, in a ring: a view keeps its list of blocks until it is released, whatever is taken
    // meanwhile. Each held view has a record of the entries it uses (and the gap left at the end of the ring before it).
    std::vector<block_view> store;
    std::vector<uint32_t> used_by; // per view held, in order: its entries and the gap before them
    size_t store_head = 0;         // the oldest entry in use
    size_t store_used = 0;         // entries in use, gaps included
    size_t used_head = 0;          // the oldest record
    size_t records = 0;            // records in use
    size_t held = 0;               // views taken and not released

    // Room for `n` entries in a row; the first of them, or no_room.
    static constexpr size_t no_room = ~size_t{ 0 };
    size_t reserve_entries(size_t n, uint32_t& consumed)
    {
        const size_t cap = store.size();
        if (records == used_by.size() || n > cap) {
            return no_room;
        }
        const size_t tail = (store_head + store_used) % cap;
        size_t gap = 0;
        size_t at = tail;
        if (tail + n > cap) {
            gap = cap - tail;
            at = 0;
        }
        if (store_used + gap + n > cap) {
            return no_room;
        }
        consumed = static_cast<uint32_t>(gap + n);
        store_used += gap + n;
        used_by[(used_head + records) % used_by.size()] = consumed;
        records++;
        return at;
    }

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
                rx_entry* const front = inst->delivery.front();
                inst->give_back(*front); // a message of several blocks: its blocks are free for the next
                const uint32_t consumed = used_by[used_head];
                used_head = (used_head + 1) % used_by.size();
                records--;
                store_head = (store_head + consumed) % store.size();
                store_used -= consumed;
                front->done = true;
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
        time_point now = in.stamp_received ? std::chrono::steady_clock::now() : time_point{};
        while (s.views.size() < max) {
            const rx_entry* e = in.delivery.peek();
            if (e == nullptr) {
                break;
            }
            uint32_t consumed = 0;
            const size_t at = s.reserve_entries(e->table != nullptr ? e->blocks : 1, consumed);
            if (at == state::no_room) {
                break; // the list of its blocks does not fit beside those held: the next call, after a release, has it
            }
            // A message of one datagram is read where it is; one of several blocks as the list of its blocks, which stay
            // where the engine placed them until the message is released.
            received_view v;
            v.peer = e->peer->id;
            v.id = e->id;
            v.size = e->size;
            v.linearized = &in.copied_linearized;
            if (e->table == nullptr) {
                v.payload = std::span<const std::byte>(e->data, e->size);
                s.store[at] = { .data = e->data, .size = e->size };
                v.blocks = std::span<const block_view>(&s.store[at], 1);
            } else {
                const size_t p = in.cfg.block_size;
                for (size_t b = 0; b < e->blocks; b++) {
                    s.store[at + b] = { .data = e->table[b], .size = std::min<size_t>(p, e->size - (b * p)) };
                }
                v.blocks = std::span<const block_view>(&s.store[at], e->blocks);
            }
#ifdef MDP_MUTATIONS
            if (e->table != nullptr && e->blocks >= 2 && mutation::active("swap_blocks")) {
                std::swap(s.store[at], s.store[at + 1]); // two blocks of the view in each other's place
            }
            if (e->table != nullptr && mutation::active("early_give_back")) {
                in.give_back(
                    const_cast<rx_entry&>(*e)); // the blocks are free for the next message while the application reads them
            }
#endif
            s.views.push_back(v);
            in.hand_out(*e, e->size, now);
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

message_claim::message_claim(message_claim&& other) noexcept :
    instance_(std::move(other.instance_)), peer_(std::move(other.peer_)), list_(std::move(other.list_)), slot_(other.slot_),
    spans_(other.spans_), one_(other.one_), size_(other.size_)
{
    if (slot_ != nullptr) { // the view of a slot is in the handle
        spans_ = std::span<const block_span>(&one_, 1);
    }
    other.slot_ = nullptr;
    other.spans_ = {};
    other.size_ = 0;
}

message_claim& message_claim::operator=(message_claim&& other) noexcept
{
    if (this != &other) {
        release();
        instance_ = std::move(other.instance_);
        peer_ = std::move(other.peer_);
        list_ = std::move(other.list_);
        slot_ = other.slot_;
        spans_ = other.spans_;
        one_ = other.one_;
        size_ = other.size_;
        if (slot_ != nullptr) {
            spans_ = std::span<const block_span>(&one_, 1);
        }
        other.slot_ = nullptr;
        other.spans_ = {};
        other.size_ = 0;
    }
    return *this;
}

message_claim::~message_claim()
{
    release();
}

void message_claim::release() noexcept
{
    if (peer_) {
        list_.reset(); // the blocks go back
        static_cast<mdp_peer*>(peer_.get())->drop_claim(slot_);
    }
    slot_ = nullptr;
    spans_ = {};
    size_ = 0;
    peer_.reset();
    instance_.reset();
}

size_t linearize(const received_view& v, std::span<std::byte> out)
{
    if (out.size() < v.size) {
        return 0;
    }
    std::atomic<uint64_t> unnamed{ 0 };
    std::atomic<uint64_t>& counter = v.linearized != nullptr ? *v.linearized : unnamed;
    std::byte* to = out.data();
    for (const block_view& b : v.blocks) {
        copy_payload_shared(counter, std::span<const std::byte>(b.data, b.size), to);
        to += b.size;
    }
    return v.size;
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
    // Entries for the blocks of the views held: those of the reassembly pool, and one for each message of one datagram.
    s->store.resize(std::min<size_t>(impl_->plan.reassembly_blocks + impl_->cfg.max_rx_queue, most_blocks_viewed));
    s->used_by.resize(impl_->cfg.max_rx_queue + 1);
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
