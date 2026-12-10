// The client of the chat example without its screen: it joins, turns typed lines into messages and received messages
// into lines to show (see protocol.h and ../README.md). One thread calls poll(), any thread may call the rest.
#pragma once

#include "protocol.h"

#include "mdp/context.h"

#include <atomic>
#include <chrono>
#include <deque>
#include <mutex>
#include <set>
#include <string>
#include <vector>

namespace chat {

class session
{
public:
    // `cfg` has what the command line gave (the log level, the memory); the session adds what the chat needs.
    session(const mdp::endpoint& server, std::string name, mdp::config cfg) :
        name_(std::move(name)), ctx_(configuration(std::move(cfg), restarted_)), server_(connect(ctx_, server))
    {
        join();
    }

    // A typed line: text for the room, /msg NAME TEXT, /who or /quit. Kept until the server has let us in.
    void input(const std::string& line)
    {
        const std::lock_guard lock(mutex_);
        typed_.push_back(line);
        flush();
    }

    // Waits up to `timeout` for messages and handles them; true when there is something new to show.
    bool poll(std::chrono::milliseconds timeout)
    {
        std::vector<mdp::received_message> batch;
        ctx_.receive(batch, 64, timeout);
        std::vector<mdp::event> events;
        ctx_.poll_events(events, 256);
        const std::lock_guard lock(mutex_);
        const size_t shown = lines_.size();
        if (done_) {
            return false;
        }
        for (const auto& m : batch) {
            take(text(m.payload.cspan()));
        }
        for (const auto& e : events) {
            if (e.type == mdp::event_type::timeout || e.type == mdp::event_type::refused_by_peer) {
                show("* a message was not delivered");
            }
        }
        watch();
        flush();
        return lines_.size() != shown;
    }

    // Leaves the room (if not left already) and stops.
    void close()
    {
        {
            const std::lock_guard lock(mutex_);
            if (joined_ && !done_) {
                send("leave");
            }
            done_ = true;
        }
        ctx_.stop(std::chrono::milliseconds(1000));
    }

    bool done() const
    {
        const std::lock_guard lock(mutex_);
        return done_;
    }

    // Why the session failed; empty when it did not.
    std::string failure() const
    {
        const std::lock_guard lock(mutex_);
        return failure_;
    }

    // The lines from number `from` on.
    std::vector<std::string> lines(size_t from = 0) const
    {
        const std::lock_guard lock(mutex_);
        return { lines_.begin() + static_cast<std::ptrdiff_t>(std::min(from, lines_.size())), lines_.end() };
    }

    std::vector<std::string> users() const
    {
        const std::lock_guard lock(mutex_);
        return { users_.begin(), users_.end() };
    }

    const std::string& name() const { return name_; }

private:
    static mdp::config configuration(mdp::config cfg, std::atomic<bool>& restarted)
    {
        configure(cfg);
        cfg.listen = mdp::resolve("0.0.0.0", "0");
        cfg.on_peer_restarted = [&restarted](mdp::peer_id, const mdp::endpoint&) { restarted = true; };
        return cfg;
    }

    static mdp::peer_id connect(mdp::context& ctx, const mdp::endpoint& server)
    {
        ctx.start();
        return ctx.connect(server);
    }

    void join()
    {
        joined_ = false;
        send("join " + name_);
    }

    void send(const std::string& message) { ctx_.send(server_, bytes(message)); }

    void show(std::string line) { lines_.push_back(std::move(line)); }

    void fail(const std::string& why)
    {
        show("* " + why);
        failure_ = why;
        done_ = true;
    }

    // The server's silence and restarts.
    void watch()
    {
        const auto info = ctx_.peer(server_);
        const bool active = info && info->active;
        if (ctx_.failed()) {
            fail("the connection failed");
        } else if (!welcomed_) {
            if (std::chrono::steady_clock::now() > give_up_) {
                fail("no answer from the server");
            }
        } else if (restarted_.exchange(false)) {
            show("* the server restarted");
            silent_ = false;
            join();
        } else if (!active && !silent_) {
            show("* the server is not answering");
            silent_ = true;
        } else if (active && silent_) {
            show("* the server is back");
            silent_ = false;
            join();
        }
    }

    void flush()
    {
        while (joined_ && !done_ && !typed_.empty()) {
            const std::string line = typed_.front();
            typed_.pop_front();
            command(line);
        }
    }

    void command(const std::string& line)
    {
        const auto [verb, rest] = split(line);
        if (line.empty()) {
            return;
        }
        if (verb == "/quit") {
            send("leave");
            done_ = true;
        } else if (verb == "/who") {
            send("who");
        } else if (verb == "/msg") {
            const auto [to, what] = split(rest);
            if (to.empty() || what.empty() || what.size() > max_text) {
                show("* usage: /msg NAME TEXT (up to 1000 bytes)");
                return;
            }
            send("msg " + std::string(rest));
            show("[you → " + printable(to) + "] " + printable(what));
        } else if (line.starts_with('/')) {
            show("* commands: /msg NAME TEXT, /who, /quit");
        } else if (line.size() > max_text) {
            show("* a message is up to 1000 bytes");
        } else {
            send("say " + line);
        }
    }

    void take(std::string_view message)
    {
        const std::string clean = printable(message);
        const auto [verb, rest] = split(clean);
        const auto [who, what] = split(rest);
        if (verb == "welcome" || verb == "who") {
            users_.clear();
            std::string list;
            for (std::string_view left = rest; !left.empty();) {
                const auto [first, others] = split(left);
                users_.emplace(first);
                list += (list.empty() ? "" : ", ") + std::string(first);
                left = others;
            }
            joined_ = welcomed_ = joined_ || verb == "welcome";
            show("* here: " + list);
        } else if (verb == "refused") {
            fail("refused: " + std::string(rest));
        } else if (verb == "said") {
            show(std::string(who) + ": " + std::string(what));
        } else if (verb == "private") {
            show("[" + std::string(who) + " → you] " + std::string(what));
        } else if (verb == "joined") {
            users_.emplace(rest);
            show("* " + std::string(rest) + " joined");
        } else if (verb == "left") {
            users_.erase(std::string(rest));
            show("* " + std::string(rest) + " left");
        } else if (verb == "error") {
            if (rest == "join first") {
                join(); // the server forgot us
            }
            show("* error: " + std::string(rest));
        }
    }

    const std::string name_;
    std::atomic<bool> restarted_{ false }; // set by a library thread
    mdp::context ctx_;
    const mdp::peer_id server_;
    const std::chrono::steady_clock::time_point give_up_ = std::chrono::steady_clock::now() + std::chrono::seconds(5);

    mutable std::mutex mutex_;
    std::deque<std::string> typed_;
    std::vector<std::string> lines_;
    std::set<std::string> users_;
    std::string failure_;
    bool joined_ = false;
    bool welcomed_ = false; // at least once
    bool silent_ = false;
    bool done_ = false;
};

} // namespace chat
