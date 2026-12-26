// One column of a waveform: how loud the audio is over a short time, and how loud its low, middle and high parts are,
// which give the column its colour. LINE IN, MAIN, the takes and the decks' tracks all use it.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <span>

namespace base
{
struct WaveColumn
{
    std::uint8_t level = 0; // 0 to 255 for the loudest sample
    // How strong each band is, up to the level, as in rekordbox's coloured waveforms. All 0 when only the level is
    // known
    std::uint8_t low = 0, mid = 0, high = 0;

    static std::uint8_t scaled(float loudness) noexcept
    {
        return static_cast<std::uint8_t>(std::lround(std::clamp(loudness, 0.0f, 1.0f) * 255.0f));
    }
    float loudness() const noexcept { return static_cast<float>(level) / 255.0f; }
    // Takes in another column: the loudest of both
    void add(const WaveColumn& c) noexcept
    {
        level = std::max(level, c.level);
        low = std::max(low, c.low);
        mid = std::max(mid, c.mid);
        high = std::max(high, c.high);
    }
    // Between this one and `next`, `share` of the way
    WaveColumn toward(const WaveColumn& next, float share) const noexcept
    {
        const auto mix = [share](std::uint8_t a, std::uint8_t b)
        {
            const auto from = static_cast<float>(a);
            return static_cast<std::uint8_t>(std::lround(from + (static_cast<float>(b) - from) * share));
        };
        return {mix(level, next.level), mix(low, next.low), mix(mid, next.mid), mix(high, next.high)};
    }
    bool operator==(const WaveColumn&) const = default;
};

// The columns `from` up to `to`, which may be parts of one, as one pixel of a smooth line: a peak keeps its height,
// and what is under the middle of its two neighbours is raised to it. `loudest` gives the loudest of the columns from
// one up to another.
template <class Loudest> WaveColumn smoothColumn(double from, double to, const Loudest& loudest) noexcept
{
    const auto smooth = [&](double a, double b)
    {
        const auto read = [&](double by)
        {
            return loudest(static_cast<std::int64_t>(std::floor(a + by)),
                           static_cast<std::int64_t>(std::floor(b + by)));
        };
        WaveColumn c = read(0);
        c.add(read(a - b).toward(read(b - a), 0.5f));
        return c;
    };
    if (to - from >= 1)
        return smooth(from, to);
    // Zoomed in: on the line between the middles of two columns
    const double at = (from + to) * 0.5 - 0.5, left = std::floor(at);
    return smooth(left, left + 1).toward(smooth(left + 1, left + 2), static_cast<float>(at - left));
}

// The loudest of the columns `from` up to `to`, silence outside of them
inline WaveColumn loudest(std::span<const WaveColumn> columns, std::int64_t from, std::int64_t to) noexcept
{
    WaveColumn most;
    const auto end = std::min(to, static_cast<std::int64_t>(columns.size()));
    for (auto i = std::max<std::int64_t>(from, 0); i < end; ++i)
        most.add(columns[static_cast<std::size_t>(i)]);
    return most;
}
} // namespace base
