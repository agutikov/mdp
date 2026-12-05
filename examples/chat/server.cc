// The server of the chat example (see protocol.h and ../README.md). Everything is in memory: who is in the room, and
// nothing else.
//
//   chat_server <ip> <port>
//
// Runs until SIGINT or SIGTERM.
#include "protocol.h"

#include "mdp/context.h"

#include <csignal>
#include <cstdio>
#include <map>
#include <string>
#include <vector>

namespace {

volatile std::sig_atomic_t interrupted = 0;

void on_signal(int /*signal*/)
{
    interrupted = 1;
}

class room
{
public:
    explicit room(mdp::context& ctx) : ctx_(ctx) {}

    void handle(mdp::peer_id from, std::string_view message)
    {
        const auto [verb, rest] = chat::split(message);
        if (verb == "join") {
            join(from, std::string(rest));
            return;
        }
        const std::string name = name_of(from);
        if (name.empty()) {
            send(from, "error join first");
        } else if (verb == "say") {
            if (check_text(from, rest)) {
                broadcast("said " + name + " " + chat::printable(rest));
            }
        } else if (verb == "msg") {
            const auto [to, what] = chat::split(rest);
            const auto it = members_.find(std::string(to));
            if (it == members_.end()) {
                send(from, "error no such user: " + chat::printable(to));
            } else if (check_text(from, what)) {
                send(it->second, "private " + name + " " + chat::printable(what));
            }
        } else if (verb == "who") {
            send(from, "who" + names());
        } else if (verb == "leave") {
            remove(name, "left");
        } else {
            send(from, "error unknown command");
        }
    }

    // Takes out the members that stopped answering.
    void expire()
    {
        std::vector<std::string> silent;
        for (const auto& [name, peer] : members_) {
            const auto info = ctx_.peer(peer);
            if (!info || !info->active) {
                silent.push_back(name);
            }
        }
        for (const std::string& name : silent) {
            remove(name, "fell silent");
        }
    }

private:
    void join(mdp::peer_id from, const std::string& name)
    {
        if (!chat::valid_name(name)) {
            send(from, "refused bad name");
            return;
        }
        const auto it = members_.find(name);
        if (it != members_.end() && it->second != from) {
            send(from, "refused name taken");
            return;
        }
        if (it != members_.end()) {
            send(from, "welcome" + names()); // asked again
            return;
        }
        const std::string before = name_of(from);
        if (!before.empty()) {
            remove(before, "left");
        }
        broadcast("joined " + name);
        members_.emplace(name, from);
        send(from, "welcome" + names());
        log(name + " joined");
    }

    void remove(const std::string& name, const char* how)
    {
        members_.erase(name);
        broadcast("left " + name);
        log(name + " " + how);
    }

    bool check_text(mdp::peer_id from, std::string_view what)
    {
        if (what.empty() || what.size() > chat::max_text) {
            send(from, "error a message is 1 to 1000 bytes");
            return false;
        }
        return true;
    }

    std::string name_of(mdp::peer_id peer) const
    {
        for (const auto& [name, id] : members_) {
            if (id == peer) {
                return name;
            }
        }
        return {};
    }

    std::string names() const
    {
        std::string list;
        for (const auto& [name, id] : members_) {
            list += " " + name;
        }
        return list;
    }

    void send(mdp::peer_id peer, const std::string& message) { ctx_.send(peer, chat::bytes(message)); }

    void broadcast(const std::string& message)
    {
        std::vector<mdp::peer_id> everyone;
        for (const auto& [name, id] : members_) {
            everyone.push_back(id);
        }
        ctx_.send(everyone, chat::bytes(message));
    }

    static void log(const std::string& line)
    {
        std::printf("%s\n", line.c_str());
        std::fflush(stdout);
    }

    mdp::context& ctx_;
    std::map<std::string, mdp::peer_id> members_;
};

} // namespace

int main(int argc, char* argv[])
{
    if (argc != 3) {
        std::fprintf(stderr, "usage: %s <ip> <port>\n", argv[0]);
        return 2;
    }
    try {
        mdp::config cfg;
        chat::configure(cfg);
        cfg.listen = mdp::resolve(argv[1], argv[2]);
        mdp::context ctx(cfg);
        std::signal(SIGINT, on_signal);
        std::signal(SIGTERM, on_signal);
        ctx.start();
        std::printf("chat server on %s\n", mdp::to_string(ctx.local_endpoint()).c_str());
        std::fflush(stdout);

        room chatroom(ctx);
        std::vector<mdp::received_message> batch;
        std::vector<mdp::event> events;
        while (interrupted == 0 && !ctx.failed()) {
            batch.clear();
            ctx.receive(batch, 64, std::chrono::milliseconds(100));
            for (const auto& m : batch) {
                chatroom.handle(m.peer, chat::text(m.payload.cspan()));
            }
            chatroom.expire();
            events.clear();
            ctx.poll_events(events, 4096);
        }
        ctx.stop(std::chrono::milliseconds(500));
        return ctx.failed() ? 1 : 0;
    } catch (const std::exception& e) {
        std::fprintf(stderr, "chat_server: %s\n", e.what());
        return 1;
    }
}
