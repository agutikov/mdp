#include "mdp/filter.h"

#include "mdp/config.h"
#include "timing.h"
#include "wire.h"

#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <mutex>
#include <random>
#include <span>
#include <vector>

namespace mdp {

struct loss_filter::state
{
    // NOLINTNEXTLINE(bugprone-random-generator-seed): rng is seeded from the configuration, below
    struct direction
    {
        std::mutex m;
        std::mt19937_64 rng;
        std::atomic<uint64_t> seen{ 0 }, dropped{ 0 }, duplicated{ 0 }, delayed{ 0 }, corrupted{ 0 };
        std::atomic<int64_t> first_drop_ns{ 0 }, last_drop_ns{ 0 };
        double drop = 0, duplicate = 0, reorder = 0, corrupt = 0;
        std::vector<fault_rule> script;
        std::chrono::microseconds outage{ 0 };
        uint64_t data_seen = 0;                             // data datagrams so far (under m)
        std::chrono::steady_clock::time_point outage_start; // the first data datagram (under m), when data_seen > 0
    };

    loss_filter_config cfg;
    direction tx, rx;
};

loss_filter::loss_filter(const loss_filter_config& cfg) : st_(std::make_shared<state>())
{
    st_->cfg = cfg;
    st_->tx.rng.seed((cfg.seed * 2) + 1);
    st_->rx.rng.seed((cfg.seed * 2) + 2);
    st_->tx.drop = cfg.tx_drop;
    st_->tx.duplicate = cfg.tx_duplicate;
    st_->tx.reorder = cfg.tx_reorder;
    st_->tx.corrupt = cfg.tx_corrupt;
    st_->tx.script = cfg.tx_script;
    st_->tx.outage = cfg.tx_outage;
    st_->rx.script = cfg.rx_script;
    st_->rx.outage = cfg.rx_outage;
    st_->rx.drop = cfg.rx_drop;
    st_->rx.duplicate = cfg.rx_duplicate;
    st_->rx.reorder = cfg.rx_reorder;
    st_->rx.corrupt = cfg.rx_corrupt;
}

namespace {

bool selects(const fault_rule& r, uint64_t position)
{
    if (position < r.first) {
        return false;
    }
    const uint64_t k = position - r.first;
    return r.period > 0 ? k % r.period < r.count : k < r.count;
}

void note_drop(auto& d)
{
    const int64_t now = to_ns(std::chrono::steady_clock::now());
    int64_t none = 0;
    d.first_drop_ns.compare_exchange_strong(none, now);
    d.last_drop_ns.store(now);
    d.dropped++;
}

// What the script says about one datagram. It works on positions among the data datagrams, and on the outage that
// starts with the first of them.
struct script_verdict
{
    bool drop = false;
    bool duplicate = false;
    std::chrono::microseconds delay{ 0 }, gap{ 0 };
};

// Under d.m.
script_verdict run_script(auto& d, std::span<const std::byte> datagram)
{
    script_verdict s;
    const bool is_data = datagram.size() >= datagram_header_size &&
                         !(wire::decode_header(datagram.first<wire::header_size>()).flags & wire::flag_service);
    if (is_data) {
        if (++d.data_seen == 1 && d.outage.count() > 0) {
            d.outage_start = std::chrono::steady_clock::now();
        }
        for (const auto& r : d.script) {
            if (!selects(r, d.data_seen)) {
                continue;
            }
            switch (r.action) {
                case fault_action::drop:
                    s.drop = true;
                    return s;
                case fault_action::duplicate:
                    s.duplicate = true;
                    s.gap = r.delay;
                    break;
                case fault_action::delay:
                    s.delay += r.delay;
                    break;
            }
        }
    }
    s.drop = d.outage.count() > 0 && d.data_seen > 0 && std::chrono::steady_clock::now() < d.outage_start + d.outage;
    return s;
}

// The faults drawn at random, added to what the script asked for. Under d.m; the order of the draws is fixed by the seed.
filter_verdict draw_faults(auto& d, const loss_filter_config& cfg, std::span<const std::byte> datagram, const script_verdict& s)
{
    filter_verdict v;
    const auto chance = [&](double p) { return std::uniform_real_distribution<double>(0, 1)(d.rng) < p; };
    const auto micros = [&](int64_t max) {
        return std::chrono::microseconds(max <= 0 ? 0 : std::uniform_int_distribution<int64_t>(0, max)(d.rng));
    };
    if (chance(d.drop)) {
        note_drop(d);
        v.drop = true;
        return v;
    }
    if (d.corrupt > 0 && datagram.size() > datagram_header_size && datagram.size() >= cfg.corrupt_min_size &&
        chance(d.corrupt)) {
        d.corrupted++;
        const size_t payload_bits = (datagram.size() - datagram_header_size) * wire::bits_per_byte;
        v.corrupt_bit = static_cast<int64_t>((datagram_header_size * wire::bits_per_byte) +
                                             std::uniform_int_distribution<size_t>(0, payload_bits - 1)(d.rng));
    }
    v.delay = cfg.delay + s.delay;
    if (chance(d.reorder)) {
        v.delay += std::chrono::microseconds(1) + micros(cfg.max_reorder_delay.count() - 1);
    }
    if (chance(d.duplicate)) {
        d.duplicated++;
        v.duplicate = true;
        v.duplicate_delay = v.delay + micros(cfg.max_duplicate_gap.count());
    } else if (s.duplicate) {
        d.duplicated++;
        v.duplicate = true;
        v.duplicate_delay = v.delay + s.gap;
    }
    if (v.delay.count() > 0) {
        d.delayed++;
    }
    return v;
}

} // namespace

packet_filter loss_filter::hook() const
{
    return [st = st_](filter_direction dir, const endpoint&, std::span<const std::byte> datagram) {
        auto& d = dir == filter_direction::tx ? st->tx : st->rx;
        std::scoped_lock lock(d.m);
        d.seen++;
        const script_verdict s = run_script(d, datagram);
        if (s.drop) {
            note_drop(d);
            filter_verdict v;
            v.drop = true;
            return v;
        }
        return draw_faults(d, st->cfg, datagram, s);
    };
}

namespace {

loss_filter_counts load(const auto& d)
{
    return {
        d.seen.load(),      d.dropped.load(),       d.duplicated.load(),   d.delayed.load(),
        d.corrupted.load(), d.first_drop_ns.load(), d.last_drop_ns.load(),
    };
}

} // namespace

loss_filter_counts loss_filter::tx_counts() const
{
    return load(st_->tx);
}

loss_filter_counts loss_filter::rx_counts() const
{
    return load(st_->rx);
}

} // namespace mdp
