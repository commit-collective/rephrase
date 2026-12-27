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
// The nearest whole number to `x`, 0 or more. std::lround is a call, and a frame draws thousands of columns.
inline std::uint8_t nearest(float x) noexcept
{
    return static_cast<std::uint8_t>((static_cast<std::int32_t>(2 * x) + 1) / 2);
}
// `a` to `b`, `share` of the way
inline std::uint8_t levelBetween(std::uint8_t a, std::uint8_t b, float share) noexcept
{
    const auto from = static_cast<float>(a);
    return nearest(from + (static_cast<float>(b) - from) * share);
}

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
        return {levelBetween(level, next.level, share), levelBetween(low, next.low, share),
                levelBetween(mid, next.mid, share), levelBetween(high, next.high, share)};
    }
    bool operator==(const WaveColumn&) const = default;
};

// The level of a column alone, for a waveform in one colour: a quarter of the work
struct WaveLevel
{
    std::uint8_t level = 0;

    void add(const WaveColumn& c) noexcept { level = std::max(level, c.level); }
    void add(const WaveLevel& c) noexcept { level = std::max(level, c.level); }
    WaveLevel toward(const WaveLevel& next, float share) const noexcept
    {
        return {levelBetween(level, next.level, share)};
    }
};

// The column that `at` is in. Through 32 bits, which the unit converts in one instruction: over a year of columns.
inline std::int64_t columnAt(double at) noexcept
{
    const auto whole = static_cast<std::int32_t>(at);
    return whole - static_cast<std::int32_t>(at < static_cast<double>(whole));
}
// A pixel of a smooth line, from its own columns and those of the pixels beside it: a peak keeps its height, and what
// is under the middle of its two neighbours is raised to it.
template <class Column> Column smoothed(const Column& before, Column own, const Column& after) noexcept
{
    own.add(before.toward(after, 0.5f));
    return own;
}
// The columns `from` up to `to`, which may be parts of one, as one pixel of a smooth line. `loudest` gives the loudest
// of the columns from one up to another.
template <class Loudest> auto smoothColumn(double from, double to, const Loudest& loudest) noexcept
{
    const auto smooth = [&](double a, double b)
    {
        const auto read = [&](double by) { return loudest(columnAt(a + by), columnAt(b + by)); };
        return smoothed(read(a - b), read(0), read(b - a));
    };
    if (to - from >= 1)
        return smooth(from, to);
    // Zoomed in: on the line between the middles of two columns
    const double at = (from + to) * 0.5 - 0.5, left = static_cast<double>(columnAt(at));
    return smooth(left, left + 1).toward(smooth(left + 1, left + 2), static_cast<float>(at - left));
}

// The loudest of the columns `from` up to `to`, silence outside of them
template <class Column = WaveColumn>
Column loudest(std::span<const WaveColumn> columns, std::int64_t from, std::int64_t to) noexcept
{
    Column most;
    const auto end = std::min(to, static_cast<std::int64_t>(columns.size()));
    for (auto i = std::max<std::int64_t>(from, 0); i < end; ++i)
        most.add(columns[static_cast<std::size_t>(i)]);
    return most;
}
} // namespace base
