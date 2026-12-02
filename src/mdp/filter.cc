#include "mdp/filter.h"

#include <atomic>
#include <mutex>
#include <random>

namespace mdp {

struct loss_filter::state
{
    struct direction
    {
        std::mutex m;
        std::mt19937_64 rng;
        std::atomic<uint64_t> seen{ 0 }, dropped{ 0 }, duplicated{ 0 }, delayed{ 0 }, corrupted{ 0 };
        double drop = 0, duplicate = 0, reorder = 0, corrupt = 0;
    };

    loss_filter_config cfg;
    direction tx, rx;
};

loss_filter::loss_filter(const loss_filter_config& cfg) : st_(std::make_shared<state>())
{
    st_->cfg = cfg;
    st_->tx.rng.seed(cfg.seed * 2 + 1);
    st_->rx.rng.seed(cfg.seed * 2 + 2);
    st_->tx.drop = cfg.tx_drop;
    st_->tx.duplicate = cfg.tx_duplicate;
    st_->tx.reorder = cfg.tx_reorder;
    st_->tx.corrupt = cfg.tx_corrupt;
    st_->rx.drop = cfg.rx_drop;
    st_->rx.duplicate = cfg.rx_duplicate;
    st_->rx.reorder = cfg.rx_reorder;
    st_->rx.corrupt = cfg.rx_corrupt;
}

packet_filter loss_filter::hook() const
{
    auto st = st_;
    return [st](filter_direction dir, const endpoint&, std::span<const std::byte> datagram) {
        auto& d = dir == filter_direction::tx ? st->tx : st->rx;
        filter_verdict v;
        std::lock_guard<std::mutex> lock(d.m);
        auto chance = [&](double p) { return std::uniform_real_distribution<double>(0, 1)(d.rng) < p; };
        auto micros = [&](int64_t max) {
            return std::chrono::microseconds(max <= 0 ? 0 : std::uniform_int_distribution<int64_t>(0, max)(d.rng));
        };
        d.seen++;
        if (chance(d.drop)) {
            d.dropped++;
            v.drop = true;
            return v;
        }
        if (d.corrupt > 0 && datagram.size() > datagram_header_size && datagram.size() >= st->cfg.corrupt_min_size &&
            chance(d.corrupt)) {
            d.corrupted++;
            size_t payload_bits = (datagram.size() - datagram_header_size) * 8;
            v.corrupt_bit = static_cast<int64_t>(datagram_header_size * 8 +
                                                 std::uniform_int_distribution<size_t>(0, payload_bits - 1)(d.rng));
        }
        v.delay = st->cfg.delay;
        if (chance(d.reorder)) {
            v.delay += std::chrono::microseconds(1) + micros(st->cfg.max_reorder_delay.count() - 1);
        }
        if (chance(d.duplicate)) {
            d.duplicated++;
            v.duplicate = true;
            v.duplicate_delay = v.delay + micros(st->cfg.max_duplicate_gap.count());
        }
        if (v.delay.count() > 0) {
            d.delayed++;
        }
        return v;
    };
}

static loss_filter_counts load(const auto& d)
{
    return { d.seen.load(), d.dropped.load(), d.duplicated.load(), d.delayed.load(), d.corrupted.load() };
}

loss_filter_counts loss_filter::tx_counts() const
{
    return load(st_->tx);
}

loss_filter_counts loss_filter::rx_counts() const
{
    return load(st_->rx);
}

} // namespace mdp
