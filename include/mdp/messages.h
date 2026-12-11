#pragma once

/**
 * @file
 * Types of the messaging API of mdp::context: sending, receiving, events,
 * message states and peers.
 *
 * Messages are sent to peers with context::send() / send_batch(); each
 * (message, peer) pair gets its own id. A message is retransmitted until the
 * peer confirms it or the retry limit is reached; the peer's application gets
 * it at most once, and exactly once when it is delivered and the application
 * goes on receiving; a message the peer refused because it is closing was not delivered. A
 * message of up to config::max_message_size bytes is accepted; one that does not
 * fit a block (config::block_size) is sent as blocks and delivered whole.
 * What a message went through is reported by events (context::poll_events())
 * and queried with context::message_state().
 */

#include "mdp/buffer.h"
#include "mdp/config.h"

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace mdp {

/** Result of handing one message to the library for one peer. */
// NOLINTNEXTLINE(performance-enum-size): the type of the enum is part of the interface
enum class send_status
{
    ok,                   // queued; `id` is valid
    queue_full,           // no room now: config::max_enqueued_messages already wait for this peer, or the memory of the
                          // context has no slot or blocks for it; try again later
    message_too_large,    // never admitted: above config::max_message_size or above what one peer can hold of the send
                          // memory (statistics memory.max_send_message_size)
    empty_message,        // zero-length payloads are not supported
    unknown_peer,         // no such peer id
    peer_blacklisted,     // the peer is blacklisted (context::blacklist())
    stopped,              // the context was stopped, or is stopping (closing)
    id_space_exhausted,   // the peer's message ids ran out; the instance fails with error_code::id_space_exhausted
    datagram_exceeds_mtu, // the largest datagram does not fit the path to the peer (see "Datagram size and the MTU" in
                          // mdp/context.h)
};

const char* to_string(send_status status);

/** One (message, peer) pair handed to send(); `id` is 0 unless `status` is ok. */
struct sent_message
{
    peer_id peer = 0;
    msg_id id = 0;
    send_status status = send_status::ok;
};

/** One message for send_batch(): one payload for each of `peers`. */
struct outgoing_message
{
    std::span<const peer_id> peers;
    std::span<const std::byte> payload;
};

/** A message handed to the application by context::receive(). */
struct received_message
{
    peer_id peer = 0;
    msg_id id = 0; // the id the sender gave it
    mdp::buffer payload;
};

// NOLINTNEXTLINE(performance-enum-size): the type of the enum is part of the interface
enum class event_type
{
    delivered, // the peer confirmed the message: it is in the peer's application memory and the sender may release its buffer
    timeout,   // given up after the retry limit: the outcome is unknown (the peer may have it)
    refused_by_peer, // the peer is closing and refused the message: it was not stored, known not delivered
    peer_restarted,  // the peer started a new run before confirming the message: the outcome is unknown (it may have had it)
    datagram_exceeds_mtu, // the kernel refused a datagram to the peer as larger than the path MTU: the peer is refused, nothing
                          // more is sent to it, the outcome is unknown
};

/** Something that happened to the message `id` sent to `peer`. */
struct event
{
    event_type type = event_type::delivered;
    peer_id peer = 0;
    msg_id id = 0;
};

/** Where a message sent to a peer is. */
// NOLINTNEXTLINE(performance-enum-size): the type of the enum is part of the interface
enum class message_status
{
    unknown,              // never sent, or older than config::max_tracked_messages
    queued,               // accepted by send(), not yet handed to the kernel
    sent,                 // handed to the kernel, not confirmed
    delivered,            // the peer confirmed it: it is in the peer's application memory and the buffer may be released
    timed_out,            // given up after the retry limit; the outcome is unknown
    refused_by_peer,      // the peer is closing and refused it: known not delivered (send it elsewhere)
    peer_restarted,       // the peer started a new run before confirming it; the outcome is unknown
    datagram_exceeds_mtu, // ended because a datagram did not fit the path MTU to the peer; the outcome is unknown
};

const char* to_string(message_status status);

struct message_info
{
    msg_id id = 0;
    message_status status = message_status::unknown;
};

/** Which peers context::peers() lists. */
// NOLINTNEXTLINE(performance-enum-size): the type of the enum is part of the interface
enum class peer_selection
{
    active,    // a datagram arrived from the peer within config::peer_heartbeat_timeout
    connected, // pinned by connect() and not disconnected
    all,       // every peer in the table, blacklisted ones included
};

struct peer_info
{
    peer_id id = 0;
    endpoint address;
    bool connected = false; // pinned: never evicted
    bool active = false;
    bool blacklisted = false;
    bool mtu_refused =
        false; // a datagram does not fit the path to the peer: nothing is sent to it (connect() again once the path changed)
};

} // namespace mdp
