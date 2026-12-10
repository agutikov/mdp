// The plain terminal of the chat client (boilerplate): lines read from standard input, lines written to standard output.
// What the lines mean, and every MDP call, is in session.h.
#include "ui.h"

#include <array>
#include <cstdio>
#include <string>

#include <poll.h>
#include <unistd.h>

namespace chat {

int run_plain(session& session)
{
    std::string pending;
    bool input_open = true;
    size_t shown = 0;
    while (!session.done()) {
        pollfd in{ .fd = STDIN_FILENO, .events = POLLIN, .revents = 0 };
        if (input_open && ::poll(&in, 1, 0) > 0) {
            std::array<char, 4096> chunk{};
            const ssize_t n = ::read(STDIN_FILENO, chunk.data(), chunk.size());
            if (n > 0) {
                pending.append(chunk.data(), static_cast<size_t>(n));
                for (size_t end = pending.find('\n'); end != std::string::npos; end = pending.find('\n')) {
                    session.input(pending.substr(0, end));
                    pending.erase(0, end + 1);
                }
            } else {
                input_open = false;
                session.input("/quit");
            }
        }
        session.poll(std::chrono::milliseconds(50));
        for (const std::string& line : session.lines(shown)) {
            std::printf("%s\n", line.c_str());
            shown++;
        }
        std::fflush(stdout);
    }
    session.close();
    return session.failure().empty() ? 0 : 1;
}

} // namespace chat
