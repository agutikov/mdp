// The client of the chat example: a terminal screen made with FTXUI, or plain lines on standard input and output.
//
//   chat_client <ip> <port> <name> [--plain]
//
// Type a line to say it to the room; /msg NAME TEXT says it to one, /who lists who is there, /quit and Ctrl-C leave.
// With --plain the end of standard input leaves too. Exit status 1 when the server refused the name or did not answer.
#include "session.h"

#include <ftxui/component/component.hpp>
#include <ftxui/component/screen_interactive.hpp>
#include <ftxui/dom/elements.hpp>

#include <array>
#include <cstdio>
#include <string>
#include <thread>

#include <poll.h>
#include <unistd.h>

namespace {

int run_plain(chat::session& session)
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

int run_screen(chat::session& session, const std::string& server)
{
    using namespace ftxui;
    auto screen = ScreenInteractive::Fullscreen();
    screen.ForceHandleCtrlC(false); // Ctrl-C leaves the room like /quit, not by a signal

    std::string typed;
    InputOption option;
    option.multiline = false;
    option.on_enter = [&] {
        session.input(typed);
        typed.clear();
    };
    auto input = Input(&typed, "a message, /msg NAME TEXT, /who, /quit", option);

    auto view = Renderer(input, [&] {
        constexpr size_t scrollback = 500;
        const auto all = session.lines();
        Elements messages;
        for (size_t i = all.size() > scrollback ? all.size() - scrollback : 0; i < all.size(); i++) {
            messages.push_back(paragraph(all[i]));
        }
        if (!messages.empty()) {
            messages.back() = messages.back() | focus; // the frame follows the last line
        }
        Elements users;
        for (const std::string& user : session.users()) {
            users.push_back(user == session.name() ? text(user) | bold : text(user));
        }
        return vbox({
                   text(" mdp chat — " + session.name() + " @ " + server) | bold,
                   separator(),
                   hbox({
                       vbox(std::move(messages)) | yframe | flex,
                       separator(),
                       vbox(std::move(users)) | size(WIDTH, EQUAL, 20),
                   }) | flex,
                   separator(),
                   hbox({ text("> "), input->Render() | flex }),
               }) |
               border;
    });
    view = CatchEvent(view, [&](const Event& event) {
        if (event != Event::CtrlC) {
            return false;
        }
        screen.Exit();
        return true;
    });

    std::jthread network([&](const std::stop_token& stop) {
        while (!stop.stop_requested()) {
            if (session.done()) {
                screen.Post(screen.ExitLoopClosure()); // again until the loop, which may not run yet, has ended
                std::this_thread::sleep_for(std::chrono::milliseconds(50));
            } else if (session.poll(std::chrono::milliseconds(50))) {
                screen.PostEvent(Event::Custom); // draw again
            }
        }
    });
    screen.Loop(view);
    network.request_stop();
    network.join();
    session.close();
    if (!session.failure().empty()) {
        std::fprintf(stderr, "chat_client: %s\n", session.failure().c_str());
        return 1;
    }
    return 0;
}

} // namespace

int main(int argc, char* argv[])
{
    const bool plain = argc == 5 && std::string(argv[4]) == "--plain";
    if (argc != 4 && !plain) {
        std::fprintf(stderr, "usage: %s <ip> <port> <name> [--plain]\n", argv[0]);
        return 2;
    }
    try {
        const mdp::endpoint server = mdp::resolve(argv[1], argv[2]);
        chat::session session(server, argv[3]);
        return plain ? run_plain(session) : run_screen(session, mdp::to_string(server));
    } catch (const std::exception& e) {
        std::fprintf(stderr, "chat_client: %s\n", e.what());
        return 1;
    }
}
