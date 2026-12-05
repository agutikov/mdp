// The application protocol of the chat example (../README.md): every message is one MDP message of text, a verb and
// what belongs to it, separated by single spaces.
//
//   client -> server   join NAME | say TEXT | msg NAME TEXT | who | leave
//   server -> client   welcome NAME... | refused REASON | said NAME TEXT | private NAME TEXT | joined NAME |
//                      left NAME | who NAME... | error TEXT
//
// A NAME is 1 to 32 of A-Z a-z 0-9 _ -; a TEXT is 1 to 1000 bytes. Control characters in a text are replaced by '?'.
// Messages arrive in the order they were received, so lines can change places when a datagram is lost and sent again.
#pragma once

#include "mdp/config.h"

#include <chrono>
#include <cstddef>
#include <span>
#include <string>
#include <string_view>
#include <utility>

namespace chat {

inline constexpr size_t max_name = 32;
inline constexpr size_t max_text = 1000;

// The first word and what follows the space after it.
inline std::pair<std::string_view, std::string_view> split(std::string_view line)
{
    const size_t space = line.find(' ');
    if (space == std::string_view::npos) {
        return { line, {} };
    }
    return { line.substr(0, space), line.substr(space + 1) };
}

inline bool valid_name(std::string_view name)
{
    constexpr std::string_view allowed = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_-";
    return !name.empty() && name.size() <= max_name && name.find_first_not_of(allowed) == std::string_view::npos;
}

// `text` as it may be written to a terminal: the control characters, in ASCII and as the two UTF-8 bytes of U+0080 to
// U+009F, become '?'. Both ends apply it to what they receive.
inline std::string printable(std::string_view text)
{
    std::string out;
    out.reserve(text.size());
    for (size_t i = 0; i < text.size(); i++) {
        const auto c = static_cast<unsigned char>(text[i]);
        const auto next = i + 1 < text.size() ? static_cast<unsigned char>(text[i + 1]) : 0U;
        if (c == 0xc2U && next >= 0x80U && next <= 0x9fU) {
            out += '?';
            i++;
        } else {
            out += c < 0x20U || c == 0x7fU ? '?' : text[i];
        }
    }
    return out;
}

inline std::span<const std::byte> bytes(const std::string& message)
{
    return std::as_bytes(std::span(message));
}

inline std::string_view text(std::span<const std::byte> message)
{
    // the bytes of a message read as characters
    return { reinterpret_cast<const char*>(message.data()), message.size() };
}

// What both ends configure: a peer silent for 3 s is gone.
inline void configure(mdp::config& cfg)
{
    cfg.peer_heartbeat_timeout = std::chrono::milliseconds(3000);
    cfg.log.level = spdlog::level::err;
}

} // namespace chat
