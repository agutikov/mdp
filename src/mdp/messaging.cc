// The messaging API of mdp::context: peers, send, receive, events, states.

#include "mdp/context.h"

#include "engine.h"
#include "instance.h"
#include "mdp/buffer.h"
#include "mdp/config.h"
#include "mdp/messages.h"
#include "mdp/stats.h"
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
#include <mutex>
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

using payload_ptr = std::shared_ptr<const mdp::buffer>;

// The socket is IPv4: a record of another address could never be sent to.
void require_v4(const endpoint& address, const char* call)
{
    if (!address.address().is_v4()) {
        throw std::invalid_argument(std::string("mdp::context::") + call + "(): only IPv4 is supported");
    }
}

// Queues one message; `copy` is made on first use, so that a message for several
// peers is copied once.
sent_message queue_one(const context::impl& in, peer_id id, std::span<const std::byte> payload, payload_ptr& copy)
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
    if (payload.size() > in.cfg.max_message_size) {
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
    // A message of one datagram is copied into a slot of each peer; a larger one is copied once and shared.
    if (!copy && payload.size() > in.cfg.block_size) {
        copy = std::make_shared<const buffer>(payload);
    }
    switch (peer->enqueue(payload, copy, in.cfg.max_enqueued_messages, r.id)) {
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
        peer_table::lookup found = in.peers.get_or_create_peer(address);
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
    payload_ptr copy;
    return queue_one(*impl_, peer, payload, copy);
}

std::vector<sent_message> context::send(std::span<const peer_id> peers, std::span<const std::byte> payload)
{
    payload_ptr copy;
    std::vector<sent_message> r;
    r.reserve(peers.size());
    std::ranges::transform(peers, std::back_inserter(r), [&](peer_id id) { return queue_one(*impl_, id, payload, copy); });
    return r;
}

std::vector<sent_message> context::send_batch(std::span<const outgoing_message> messages)
{
    std::vector<sent_message> r;
    for (const auto& m : messages) {
        payload_ptr copy;
        std::ranges::transform(
            m.peers, std::back_inserter(r), [&](peer_id id) { return queue_one(*impl_, id, m.payload, copy); });
    }
    return r;
}

namespace {

// Waits for `ready` the way config::engine_idle says: spinning for config::engine_spin (or all of `timeout`, or not at
// all), then asleep. `lock` holds the consumers' mutex of `gate` afterwards.
template<class Ready>
void wait_for_work(const config& cfg,
                   sleepers& gate,
                   std::unique_lock<std::mutex>& lock,
                   std::chrono::milliseconds timeout,
                   Ready ready)
{
    if (timeout.count() <= 0) {
        lock.lock();
        return;
    }
    const auto start = std::chrono::steady_clock::now();
    if (cfg.engine_idle != engine_idle_policy::sleep) {
        const auto spin = cfg.engine_idle == engine_idle_policy::spin
                              ? std::chrono::nanoseconds(timeout)
                              : std::min<std::chrono::nanoseconds>(cfg.engine_spin, timeout);
        while (!ready() && std::chrono::steady_clock::now() - start < spin) {
            spin_yield();
        }
    }
    lock.lock();
    const std::chrono::nanoseconds left = std::chrono::nanoseconds(timeout) - (std::chrono::steady_clock::now() - start);
    if (!ready() && left.count() > 0) {
        gate.wait_for(lock, left, ready);
    }
}

} // namespace

size_t context::receive(std::vector<received_message>& out, size_t max, std::chrono::milliseconds timeout)
{
    struct taken_message
    {
        mdp_peer* peer = nullptr; // stays until its entry is counted out below
        msg_id id = 0;
        std::chrono::steady_clock::time_point entered;
        uint64_t size = 0;
    };
    std::vector<taken_message> taken;
    bool released = false; // the queue is short enough again for the confirmations held back
    {
        std::unique_lock<std::mutex> lock(impl_->rx.mutex, std::defer_lock);
        wait_for_work(impl_->cfg, impl_->rx, lock, timeout, [&] { return !impl_->delivery.empty() || impl_->stopping(); });
        while (taken.size() < max) {
            rx_entry* e = impl_->delivery.front();
            if (e == nullptr) {
                break;
            }
            // A message of one datagram is copied out of its delivery block, which is free from then on; the buffer of
            // a reassembled one is handed over.
            buffer payload = e->data != nullptr ? buffer(std::span<const std::byte>(e->data, e->size)) : std::move(e->whole);
            const uint64_t size = payload.size();
            out.push_back({ .peer = e->peer->id, .id = e->id, .payload = std::move(payload) });
            if (e->data != nullptr) {
                impl_->blocks_of_delivery.done(e->chunk);
            }
            add(e->peer->ctrs.messages_delivered);
            add(impl_->ctrs.messages_delivered);
            taken.push_back({ .peer = e->peer, .id = e->id, .entered = e->entered, .size = size });
            impl_->delivery.pop();
        }
        const size_t waiting = impl_->delivery.size();
        if (waiting == 0 && !taken.empty()) {
            impl_->rx_drained_cv.notify_all();
        }
        released = waiting <= impl_->hold_above && waiting + taken.size() > impl_->hold_above;
    }
    if (released) {
        impl_->wake.notify();
    }
    // The application has the messages; taking them tells the senders nothing more than that held confirmations may go.
    const auto now = std::chrono::steady_clock::now();
    size_t run = 0; // taken messages of one peer in a row, not yet counted out
    for (size_t i = 0; i < taken.size(); i++) {
        const auto& [peer, id, entered, size] = taken[i];
        if (impl_->latency) {
            const auto wait = now - entered;
            impl_->latency->record(latency_kind::receive_wait, wait);
            peer->latency->record(latency_kind::receive_wait, wait);
        }
        if (impl_->trace) {
            impl_->trace->record({
                .kind = record_kind::received,
                .peer = peer->id,
                .id = id,
                .size = size,
                .sent_ns = to_ns(entered),
                .first_tx_ns = 0,
                .end_ns = to_ns(now),
            });
        }
        // Only now are the messages out of the delivery queue for eviction: the record may go once they are counted.
        run++;
        if (i + 1 == taken.size() || taken[i + 1].peer != peer) {
            peer->delivery_out.fetch_add(run, std::memory_order_release);
            run = 0;
        }
    }
    return taken.size();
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
