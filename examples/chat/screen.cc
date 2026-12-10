// The screen of the chat client (boilerplate): an FTXUI terminal user interface over a session. What the lines mean, and
// every MDP call, is in session.h; this file draws them and hands the typed lines to the session.
#include "ui.h"

#include <ftxui/component/component.hpp>
#include <ftxui/component/screen_interactive.hpp>
#include <ftxui/dom/elements.hpp>

#include <cstdio>
#include <string>
#include <thread>

namespace chat {

int run_screen(session& session, const std::string& server)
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
            users.push_back(user == session.name() ? ftxui::text(user) | bold : ftxui::text(user));
        }
        return vbox({
                   ftxui::text(" mdp chat — " + session.name() + " @ " + server) | bold,
                   separator(),
                   hbox({
                       vbox(std::move(messages)) | yframe | flex,
                       separator(),
                       vbox(std::move(users)) | size(WIDTH, EQUAL, 20),
                   }) | flex,
                   separator(),
                   hbox({ ftxui::text("> "), input->Render() | flex }),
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

} // namespace chat
