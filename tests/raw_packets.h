// Builds datagrams of the wire format for tests that talk to a context through
// a plain UDP socket. Uses the library's own wire functions (src/mdp/wire.h);
// the byte layout itself is pinned by test_wire.cc on fixed vectors.
#pragma once

#include "mdp/config.h"
#include "wire.h"

#include <arpa/inet.h>
#include <cstdint>
#include <initializer_list>
#include <netinet/in.h>
#include <span>
#include <sys/socket.h>
#include <unistd.h>

namespace raw {

using bytes = std::span<const std::byte>;

// Header plus payload; `size_field` (when >= 0) replaces the declared size and
// `checksum` stores the crc (otherwise 0).
inline mdp::buffer datagram(uint8_t flags,
                            uint64_t id,
                            bytes payload,
                            int64_t size_field = -1,
                            bool checksum = true,
                            uint32_t block = 0)
{
    mdp::buffer d(mdp::wire::header_size + payload.size());
    mdp::wire::header h;
    h.flags = flags;
    h.id = id;
    h.size = size_field >= 0 ? static_cast<uint32_t>(size_field) : static_cast<uint32_t>(payload.size());
    h.block = block;
    std::span<std::byte, mdp::wire::header_size> hb(d.data(), mdp::wire::header_size);
    mdp::wire::encode_header(h, hb);
    std::copy(payload.begin(), payload.end(), d.data() + mdp::wire::header_size);
    mdp::wire::seal(hb, payload, checksum);
    return d;
}

// Block `block` of a message of `total` bytes; `payload` is the whole datagram payload.
inline mdp::buffer block_datagram(uint64_t id, uint32_t total, uint32_t block, bytes payload, bool checksum = true)
{
    return datagram(mdp::wire::flag_multipart, id, payload, total, checksum, block);
}

// A payload of `n` bytes, all `fill`.
inline mdp::buffer filled(size_t n, uint8_t fill)
{
    mdp::buffer b(n);
    std::fill(b.data(), b.data() + n, static_cast<std::byte>(fill));
    return b;
}

// Words in network byte order.
inline mdp::buffer words(std::initializer_list<uint64_t> w)
{
    mdp::buffer b(w.size() * 8);
    size_t i = 0;
    for (uint64_t x : w) {
        mdp::wire::put_u64(std::span<std::byte, 8>(b.data() + i, 8), x);
        i += 8;
    }
    return b;
}

constexpr uint64_t received(uint64_t id)
{
    return mdp::wire::make_entry(mdp::wire::entry_received, id);
}
// An entry of the type that no longer exists (the application took the message): a datagram that carries one is malformed.
constexpr uint64_t unassigned_entry(uint64_t id)
{
    return mdp::wire::make_entry(0x08, id);
}

// The incarnation of the raw peer unless a test says otherwise.
constexpr uint64_t peer_incarnation = mdp::wire::make_incarnation(1'700'000'000'000, 4242);

// A confirmation datagram: watermark, the sender's incarnation and entries;
// `answers` is the incarnation of the receiver's run it answers (0: none).
inline mdp::buffer confirmation(uint64_t watermark,
                                std::initializer_list<uint64_t> entries,
                                uint64_t answers = 0,
                                uint64_t incarnation = peer_incarnation)
{
    mdp::buffer b(8 * (2 + entries.size()));
    size_t i = 0;
    mdp::wire::put_u64(std::span<std::byte, 8>(b.data(), 8), watermark);
    mdp::wire::put_u64(std::span<std::byte, 8>(b.data() + 8, 8), incarnation);
    i = 8;
    for (uint64_t e : entries) {
        i += 8;
        mdp::wire::put_u64(std::span<std::byte, 8>(b.data() + i, 8), e);
    }
    return datagram(mdp::wire::flag_service | mdp::wire::service_confirmation, answers, b.cspan());
}

// A UDP socket bound to a loopback port that sends to one destination.
struct socket_to
{
    int fd;
    int port;
    explicit socket_to(const mdp::endpoint& dst) : dst_(dst)
    {
        fd = socket(AF_INET, SOCK_DGRAM, 0);
        sockaddr_in a{};
        a.sin_family = AF_INET;
        a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        bind(fd, reinterpret_cast<sockaddr*>(&a), sizeof(a));
        socklen_t l = sizeof(a);
        getsockname(fd, reinterpret_cast<sockaddr*>(&a), &l);
        port = ntohs(a.sin_port);
    }
    ~socket_to() { close(fd); }
    void send(bytes p)
    {
        sockaddr_in a{};
        a.sin_family = AF_INET;
        a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        a.sin_port = htons(dst_.port());
        sendto(fd, p.data(), p.size(), 0, reinterpret_cast<sockaddr*>(&a), sizeof(a));
    }

private:
    mdp::endpoint dst_;
};

} // namespace raw
