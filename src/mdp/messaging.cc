// The messaging API of mdp::context: peers, send, receive, events, states.

#include "mdp/context.h"

#include "engine.h"
#include "instance.h"
#include "mdp/buffer.h"
#include "mdp/config.h"
#include "mdp/messages.h"
#include "block_list.h"
#include "payload_copy.h"
#include "peer.h"
#include "sender_window.h"
#include "stat_counters.h"
#include "timing.h"
#include "wake.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <iterator>
#include <memory>
#include <memory_resource>
#include <mutex>
#include <new>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace mdp {

const char* to_string(send_status status)
{
    switch (status) {
        case send_status::ok:
            return "ok";
        case send_status::queue_full:
            return "queue_full";
        case send_status::message_too_large:
            return "message_too_large";
        case send_status::empty_message:
            return "empty_message";
        case send_status::unknown_peer:
            return "unknown_peer";
        case send_status::peer_blacklisted:
            return "peer_blacklisted";
        case send_status::stopped:
            return "stopped";
        case send_status::id_space_exhausted:
            return "id_space_exhausted";
        case send_status::datagram_exceeds_mtu:
            return "datagram_exceeds_mtu";
    }
    return "?";
}

const char* to_string(message_status status)
{
    switch (status) {
        case message_status::unknown:
            return "unknown";
        case message_status::queued:
            return "queued";
        case message_status::sent:
            return "sent";
        case message_status::delivered:
            return "delivered";
        case message_status::timed_out:
            return "timed_out";
        case message_status::refused_by_peer:
            return "refused_by_peer";
        case message_status::peer_restarted:
            return "peer_restarted";
        case message_status::datagram_exceeds_mtu:
            return "datagram_exceeds_mtu";
    }
    return "?";
}

namespace {

// The socket is IPv4: a record of another address could never be sent to.
void require_v4(const endpoint& address, const char* call)
{
    if (!address.address().is_v4()) {
        throw std::invalid_argument(std::string("mdp::context::") + call + "(): only IPv4 is supported");
    }
}

// Queues one message. A message of one datagram is copied into a slot of the peer, a larger one into blocks claimed for it,
// for each peer: the library's copy of it, counted (statistics `copies`).
sent_message queue_one(context::impl& in, peer_id id, std::span<const std::byte> payload)
{
    sent_message r;
    r.peer = id;
    if (in.stopping() || in.closing.load(std::memory_order_acquire)) {
        r.status = send_status::stopped;
        return r;
    }
    if (payload.empty()) {
        r.status = send_status::empty_message;
        return r;
    }
    if (payload.size() > in.plan.max_send_message_size) {
        r.status = send_status::message_too_large;
        return r;
    }
    const auto peer = in.peers.get_peer_by_id(id);
    if (!peer) {
        r.status = send_status::unknown_peer;
        return r;
    }
    if (peer->blacklisted.load(std::memory_order_relaxed)) {
        r.status = send_status::peer_blacklisted;
        return r;
    }
    if (peer->mtu_refused.load(std::memory_order_relaxed)) {
        r.status = send_status::datagram_exceeds_mtu;
        return r;
    }
    // A message of one datagram is copied into a slot of each peer; a larger one into the blocks of each: all of them or
    // none.
    std::shared_ptr<block_list> list;
    if (payload.size() > in.cfg.block_size) {
        if (block_list::make(list, in.mem.send_blocks, in.mem.large, peer->memory.index(), payload.size(), false, peer) !=
            block_list::made::ok) {
            add_unlocked(in.ctrs.messages_refused_memory);
            r.status = send_status::queue_full;
            return r;
        }
        const size_t p = in.cfg.block_size;
        for (size_t b = 0; b < list->count(); b++) {
            copy_payload_shared(peer->copied_in_blocks, payload.subspan(b * p, list->length_of(b)), list->block(b));
        }
    }
    switch (peer->enqueue(payload, list, in.cfg.max_enqueued_messages, r.id)) {
        case mdp_peer::enqueue_result::ok:
            in.wake.notify();
            break;
        case mdp_peer::enqueue_result::full:
            r.status = send_status::queue_full;
            r.id = 0;
            break;
        case mdp_peer::enqueue_result::exhausted:
            r.status = send_status::id_space_exhausted;
            r.id = 0;
            break;
        case mdp_peer::enqueue_result::evicted: // since the lookup above
            r.status = send_status::unknown_peer;
            r.id = 0;
            break;
        case mdp_peer::enqueue_result::sealed: // the instance began to stop since the check above
            r.status = send_status::stopped;
            r.id = 0;
            break;
        case mdp_peer::enqueue_result::path_refused: // since the check above
            r.status = send_status::datagram_exceeds_mtu;
            r.id = 0;
            break;
        case mdp_peer::enqueue_result::no_memory: // the memory of larger messages has no room for the message's blocks
            add(in.ctrs.messages_refused_memory);
            r.status = send_status::queue_full;
            r.id = 0;
            break;
    }
    return r;
}

// The record of `address`, made if there is none, with `change` applied to it under its producer lock. A record that
// is being evicted is not changed: the engine removes it from the table right after marking it, and the
// new record is taken then.
template<class F>
peer_table::lookup change_peer(context::impl& in, const endpoint& address, F change)
{
    for (;;) {
        peer_table::lookup found;
        try {
            found = in.peers.get_or_create_peer(address);
        } catch (const peer_limit_error&) {
            add_unlocked(in.ctrs.peers_refused_limit);
            throw;
        }
        {
            std::scoped_lock lock(found.peer->mtx);
            if (!found.peer->evicted) {
                change(*found.peer);
                return found;
            }
        }
        std::this_thread::yield();
    }
}

peer_info info_of(const context::impl& in, const mdp_peer& p)
{
    peer_info i;
    i.id = p.id;
    i.address = p.addr;
    i.connected = p.pinned.load(std::memory_order_relaxed);
    i.blacklisted = p.blacklisted.load(std::memory_order_relaxed);
    i.mtu_refused = p.mtu_refused.load(std::memory_order_relaxed);
    const int64_t last = p.last_rx_ns.load(std::memory_order_relaxed);
    if (last != 0) {
        const std::chrono::nanoseconds age{ to_ns(std::chrono::steady_clock::now()) - last };
        i.active = age <= in.cfg.peer_heartbeat_timeout;
    }
    return i;
}

} // namespace

peer_id context::connect(const endpoint& address)
{
    require_v4(address, "connect");
    // The route is looked up every time: a peer refused earlier is accepted again once the path
    // carries the largest datagram.
    const auto mtu = impl_->lookup_mtu(address);
    if (mtu && !datagram_fits_mtu(*mtu, impl_->cfg.block_size)) {
        const size_t datagram = max_datagram_on_wire(impl_->cfg.block_size);
        const auto peer = impl_->peers.get_peer_by_addr(address);
        if (!peer) {
            // Refused before a record exists: counted for the instance only.
            add_unlocked(impl_->ctrs.peers_refused_mtu);
            SPDLOG_LOGGER_ERROR(
                impl_->log,
                "[peers] peer {} refused (connect): the largest datagram is {} bytes (block_size {}) but the MTU of "
                "the path is {}",
                to_string(address),
                datagram,
                impl_->cfg.block_size,
                *mtu);
        } else {
            peer->path_mtu.store(*mtu, std::memory_order_relaxed);
            // Nothing is sent to a refused peer: what is queued for it or not confirmed ends here.
            bool first = false;
            {
                const engine_lock::visit visit(impl_->engine);
                std::vector<sender_window::event> events;
                first = peer->refuse_path(events);
                impl_->publish_events(*peer, events, std::chrono::steady_clock::now());
            }
            if (first) {
                impl_->note_peer_refused(*peer, *mtu, "connect");
            } else {
                impl_->count_peer_refused(*peer);
            }
            impl_->wake_consumers();
            impl_->wake.notify();
        }
        throw mtu_error("mdp::context::connect(): the largest datagram to " + to_string(address) + " is " +
                            std::to_string(datagram) + " bytes (block_size " + std::to_string(impl_->cfg.block_size) +
                            ") but the MTU of the path is " + std::to_string(*mtu) + ": IP would fragment it, which is refused",
                        *mtu,
                        datagram);
    }
    const auto [peer, created] = change_peer(*impl_, address, [&](mdp_peer& p) {
        p.path_mtu.store(mtu.value_or(0), std::memory_order_relaxed);
        p.mtu_refused.store(false, std::memory_order_relaxed);
        p.pinned.store(true, std::memory_order_relaxed);
    });
    if (created) {
        SPDLOG_LOGGER_INFO(impl_->log, "[peers] new peer {}", to_string(address));
    }
    impl_->wake.notify(); // the hello to the peer
    return peer->id;
}

bool context::disconnect(peer_id peer)
{
    const auto record = impl_->peers.get_peer_by_id(peer);
    if (!record) {
        return false;
    }
    record->pinned.store(false, std::memory_order_relaxed);
    return true;
}

void context::blacklist(const endpoint& address, bool blocked)
{
    require_v4(address, "blacklist");
    change_peer(*impl_, address, [&](mdp_peer& p) { p.blacklisted.store(blocked, std::memory_order_relaxed); });
}

bool context::reset_peer(const endpoint& address)
{
    const auto peer = impl_->peers.get_peer_by_addr(address);
    if (!peer) {
        return false;
    }
    std::vector<sender_window::event> events;
    {
        const engine_lock::visit visit(impl_->engine);
        peer->reset_run(mint_incarnation(), events);
        impl_->publish_events(*peer, events, std::chrono::steady_clock::now());
    }
    impl_->wake_consumers();
    if (impl_->cfg.on_peer_restarted) {
        impl_->cfg.on_peer_restarted(peer->id, peer->addr);
    }
    impl_->wake.notify(); // the hello of the new incarnation
    SPDLOG_LOGGER_INFO(
        impl_->log, "[peers] reset toward {}: new incarnation, {} message(s) ended", to_string(address), events.size());
    return true;
}

std::vector<peer_info> context::peers(peer_selection which) const
{
    std::vector<peer_info> r;
    for (const auto& p : impl_->peers.get_all_peers()) {
        const peer_info i = info_of(*impl_, *p);
        if (which == peer_selection::all || (which == peer_selection::connected && i.connected) ||
            (which == peer_selection::active && i.active)) {
            r.push_back(i);
        }
    }
    return r;
}

std::optional<peer_info> context::peer(peer_id id) const
{
    const auto p = impl_->peers.get_peer_by_id(id);
    if (!p) {
        return std::nullopt;
    }
    return info_of(*impl_, *p);
}

sent_message context::send(peer_id peer, std::span<const std::byte> payload)
{
    return queue_one(*impl_, peer, payload);
}

std::vector<sent_message> context::send(std::span<const peer_id> peers, std::span<const std::byte> payload)
{
    std::vector<sent_message> r;
    r.reserve(peers.size());
    std::ranges::transform(peers, std::back_inserter(r), [&](peer_id id) { return queue_one(*impl_, id, payload); });
    return r;
}

std::vector<sent_message> context::send_batch(std::span<const outgoing_message> messages)
{
    std::vector<sent_message> r;
    for (const auto& m : messages) {
        std::ranges::transform(m.peers, std::back_inserter(r), [&](peer_id id) { return queue_one(*impl_, id, m.payload); });
    }
    return r;
}

size_t context::receive(std::vector<received_message>& out, size_t max, std::chrono::milliseconds timeout)
{
    impl& in = *impl_;
    size_t taken = 0;
    size_t popped = 0;
    {
        std::unique_lock<std::mutex> lock(in.rx.mutex, std::defer_lock);
        wait_for_work(in.cfg, in.rx, lock, timeout, [&] { return in.delivery.unpassed() != 0 || in.stopping(); });
        time_point now = in.stamp_received ? std::chrono::steady_clock::now() : time_point{};
        impl::peer_run last;
        while (taken < max) {
            rx_entry* e = in.delivery.peek();
            if (e == nullptr) {
                break;
            }
            // A message is copied out of its delivery block or its blocks, which are free from then on: the memory of the
            // instance never leaves it. The application's buffer is its own, and outlives the instance.
            buffer payload(e->size);
            if (e->table == nullptr) {
                copy_payload(in.copied_out, std::span<const std::byte>(e->data, e->size), payload.data());
            } else {
                const size_t p = in.cfg.block_size;
                for (size_t b = 0; b < e->blocks; b++) {
                    const size_t length = std::min<size_t>(p, e->size - (b * p));
                    copy_payload(in.copied_out, std::span<const std::byte>(e->table[b], length), payload.data() + (b * p));
                }
                in.give_back(*e);
            }
            in.hand_out(*e, payload.size(), now);
            out.push_back({ .peer = e->peer->id, .id = e->id, .payload = std::move(payload) });
            e->done = true;
            in.delivery.pass();
            // Behind the views of a batch_receiver nothing is popped until they are released.
            popped += in.pop_done(last);
            taken++;
        }
        last.end();
        if (taken != 0 && in.delivery.unpassed() == 0) {
            in.rx_drained_cv.notify_all();
        }
    }
    // The application has the messages; taking them tells the senders nothing more than that held confirmations may go.
    in.popped_down(popped);
    return taken;
}

size_t context::poll_events(std::vector<event>& out, size_t max, std::chrono::milliseconds timeout)
{
    std::unique_lock<std::mutex> lock(impl_->ev.mutex, std::defer_lock);
    wait_for_work(impl_->cfg, impl_->ev, lock, timeout, [&] { return !impl_->events.empty() || impl_->stopping(); });
    size_t n = 0;
    while (n < max) {
        const event* e = impl_->events.front();
        if (e == nullptr) {
            break;
        }
        out.push_back(*e);
        impl_->events.pop();
        n++;
    }
    return n;
}

message_status context::message_state(peer_id peer, msg_id id) const
{
    const auto p = impl_->peers.get_peer_by_id(peer);
    return p ? p->state_of(id) : message_status::unknown;
}

std::vector<message_status> context::message_states(peer_id peer, std::span<const msg_id> ids) const
{
    std::vector<message_status> r;
    r.reserve(ids.size());
    auto p = impl_->peers.get_peer_by_id(peer);
    std::ranges::transform(
        ids, std::back_inserter(r), [&](msg_id id) { return p ? p->state_of(id) : message_status::unknown; });
    return r;
}

std::vector<message_info> context::message_states(peer_id peer) const
{
    const auto p = impl_->peers.get_peer_by_id(peer);
    return p ? p->states() : std::vector<message_info>{};
}

} // namespace mdp
