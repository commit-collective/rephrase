// How a waveform's column looks, in each style of WAVEFORM.
#pragma once

#include "base/WaveColumn.h"
#include "gui/render/DrawList.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <span>

namespace gui::home
{
enum class WaveStyle : std::uint8_t // in the order of the setting's choices
{
    Solid,     // one colour for the whole waveform
    Rgb,       // each column in one colour, mixed from its bands
    ThreeBand, // each band in its own colour: the lows behind, the mids over them, the highs in front
};

// The column's colour on RGB (ARGB, opaque), as rekordbox's: its low part is the red, the middle the green and the high
// the blue. `plain` when its bands are not known or silent.
inline std::uint32_t waveInk(const base::WaveColumn& c, std::uint32_t plain) noexcept
{
    if (std::max({c.low, c.mid, c.high}) == 0)
        return plain;
    const std::uint32_t level = std::max<std::uint32_t>(c.level, 1);
    std::uint32_t ink = 0xFF;
    for (const std::uint32_t band : {c.low, c.mid, c.high})
        ink = ink << 8 | std::min(band * 255 / level, 255u);
    return ink;
}

// The column in `style`: as tall in each of them. `plain` is its colour on SOLID, or when its bands are not known.
inline WaveBar waveBar(const base::WaveColumn& c, WaveStyle style, std::uint32_t plain) noexcept
{
    static constexpr std::uint32_t kLow = 0x2A6CFF, kMid = 0xFFA428, kLowMid = 0xA8621C, kHigh = 0xF4F4F4;
    // How tall a band is for how loud it is: the columns lift the mids and the highs, which would hide the lows here
    static constexpr float kMidTall = 0.7f, kHighTall = 0.4f;
    const float low = c.low, mid = c.mid * kMidTall, high = c.high * kHighTall, most = std::max({low, mid, high});
    if (style != WaveStyle::ThreeBand || most <= 0)
    {
        const std::uint32_t ink = (style == WaveStyle::Solid ? plain : waveInk(c, plain)) & 0xFFFFFF;
        return {{c.level, 0, 0}, 255, {ink, ink, ink}};
    }
    // The highs hide what they cover. Above them, the lows and the mids are brown where both are
    const auto tall = [&](float band)
    { return static_cast<std::uint8_t>(std::lround(std::max(band, high) / most * static_cast<float>(c.level))); };
    return {{c.level, tall(std::min(low, mid)), tall(high)}, 255, {low > mid ? kLow : kMid, kLowMid, kHigh}};
}

// A take's waveform from `from` to `to`, shares of it, as a pixel of it. Over the take's end: its last column.
// base::WaveLevel leaves its colours out.
template <class Column = base::WaveColumn>
Column takePart(std::span<const base::WaveColumn> wave, float from, float to) noexcept
{
    const auto count = static_cast<std::int64_t>(wave.size());
    const auto columns = static_cast<double>(count);
    return base::smoothColumn(static_cast<double>(from) * columns, static_cast<double>(to) * columns,
                              [&](std::int64_t a, std::int64_t b)
                              {
                                  a = std::clamp<std::int64_t>(a, 0, count - 1);
                                  return base::loudest<Column>(wave, a, std::max(b, a + 1));
                              });
}
} // namespace gui::home
