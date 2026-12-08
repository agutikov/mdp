#include "engine.h"

#include "instance.h"
#include "mdp/config.h"
#include "mdp/context.h"
#include "receiver.h"
#include "sender.h"
#include "wake.h"

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <mutex>

namespace mdp {

namespace {

using clock = std::chrono::steady_clock;

struct engine_pace
{
    clock::time_point last_work;  // when something last arrived, was published or was sent
    clock::time_point next_round; // when a round of sends is due whatever happens
    clock::time_point idle_since;
    bool idle = false;
};

// Nothing arrived, nothing was sent: spin, or sleep until something does (config::engine_idle).
void engine_idle(context::impl& inst, engine_pace& pace, clock::time_point now)
{
    const config& cfg = inst.cfg;
    // While a pause of receiving lasts the socket is not looked at (config::receive_gather_pause).
    const bool receiving = cfg.receive_gather_pause.count() == 0 || now >= inst.rstate.receive_after;
    const int socket = receiving ? inst.sock.native_handle() : -1;
    if (cfg.send_wait == send_wait_policy::fixed_sleep) {
        engine_wake::pause(cfg.send_wait_pause, socket);
        pace.next_round = now;
        return;
    }
    if (cfg.engine_idle == engine_idle_policy::spin ||
        (cfg.engine_idle == engine_idle_policy::spin_then_sleep && now - pace.last_work < cfg.engine_spin)) {
        spin_yield();
        return;
    }
    clock::time_point until = pace.next_round;
    if (!receiving) {
        until = std::min(until, inst.rstate.receive_after);
    }
    if (inst.sstate.data_after > now) {
        // Gathering: what is published meanwhile waits, so no wake-up is taken for it.
        engine_wake::pause(std::min(until, inst.sstate.data_after) - now, socket);
        return;
    }
    inst.wake.wait(until - now, inst.stop_flag, socket);
}

// One turn of the loop: receive, then a round of sends when there is a reason for one.
void engine_turn(context::impl& inst, engine_pace& pace, bool& sending)
{
    const size_t received = receive_step(inst);
    const auto now = clock::now();
    const bool published = inst.wake.pending();
    bool sent = false;
    if (received != 0 || sending || published || now >= pace.next_round) {
        const std::scoped_lock lock(inst.engine);
        inst.wake.begin_round(); // before any queue is read: work published from here on is for the next round
        sent = send_round(inst, now);
        pace.next_round = now + sender_state::max_idle_wait;
        if (inst.sstate.data_after > now) {
            pace.next_round = std::min(pace.next_round, inst.sstate.data_after);
        }
    }
    sending = sent;
    inst.wake_consumers();
    if (received != 0 || sent || published) {
        pace.last_work = now;
    }
    if (received != 0 || sent) {
        if (pace.idle) {
            inst.sstate.last_wait = now - pace.idle_since;
            pace.idle = false;
        }
        return;
    }
    if (!pace.idle) {
        pace.idle = true;
        pace.idle_since = now;
    }
    if (!inst.stopping()) {
        engine_idle(inst, pace, now);
    }
}

} // namespace

void engine_loop(context::impl& inst)
{
    engine_pace pace;
    bool sending = false;
    while (!inst.stopping()) {
        engine_turn(inst, pace, sending);
    }
}

} // namespace mdp
