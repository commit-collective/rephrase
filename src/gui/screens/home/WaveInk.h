// How a waveform's column looks, in each style of WAVEFORM.
#pragma once

#include "base/WaveColumn.h"

#include <algorithm>
#include <array>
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

// The column's colour on RGB (ARGB, opaque): red where the low part leads, green for the middle, blue for the high, and
// toward white where they are as loud. `plain` when its bands are not known or silent.
inline std::uint32_t waveInk(const base::WaveColumn& c, std::uint32_t plain) noexcept
{
    static constexpr std::array<std::array<float, 3>, 3> kBands{{{255, 60, 40}, {60, 215, 70}, {70, 140, 255}}};
    const std::array<std::uint8_t, 3> bands{c.low, c.mid, c.high};
    const float most = static_cast<float>(*std::max_element(bands.begin(), bands.end()));
    if (most <= 0)
        return plain;
    std::array<float, 3> rgb{};
    for (std::size_t b = 0; b < 3; ++b)
    {
        const float share = static_cast<float>(bands[b]) / most; // squared: the band that leads shows more
        for (std::size_t k = 0; k < 3; ++k)
            rgb[k] += share * share * kBands[b][k];
    }
    const float down = 255.0f / std::max(*std::max_element(rgb.begin(), rgb.end()), 255.0f);
    std::uint32_t ink = 0xFF;
    for (const float k : rgb)
        ink = ink << 8 | static_cast<std::uint32_t>(k * down);
    return ink;
}

// A column as the colours to draw, the tallest first. Each is `height` tall, a share of the box, over the one before.
struct WaveLayers
{
    struct Layer
    {
        float height = 0;
        std::uint32_t ink = 0;
    };
    std::array<Layer, 3> layers{};
    std::size_t count = 0;
};

// The column in `style`: as tall in each of them. `plain` is its colour on SOLID, or when its bands are not known.
inline WaveLayers waveLayers(const base::WaveColumn& c, WaveStyle style, std::uint32_t plain) noexcept
{
    static constexpr std::uint32_t kLow = 0xFF2A6CFF, kMid = 0xFFFFA428, kLowMid = 0xFFA8621C, kHigh = 0xFFF4F4F4;
    // How tall a band is for how loud it is: the columns lift the mids and the highs, which would hide the lows here
    static constexpr float kMidTall = 0.7f, kHighTall = 0.4f;
    const float low = c.low, mid = c.mid * kMidTall, high = c.high * kHighTall, most = std::max({low, mid, high});
    if (style != WaveStyle::ThreeBand || most <= 0)
        return {{{{c.loudness(), style == WaveStyle::Solid ? plain : waveInk(c, plain)}}}, 1};
    WaveLayers w;
    const auto add = [&](float band, std::uint32_t ink) { w.layers[w.count++] = {band / most * c.loudness(), ink}; };
    // The highs hide what they cover. Above them, the lows and the mids are brown where both are
    const float taller = std::max(low, mid), both = std::min(low, mid);
    if (taller > high)
        add(taller, low > mid ? kLow : kMid);
    if (both > high)
        add(both, kLowMid);
    if (high > 0)
        add(high, kHigh);
    return w;
}

// A take's waveform from `from` to `to`, shares of it, as a pixel of it. Over the take's end: its last column
inline base::WaveColumn takePart(std::span<const base::WaveColumn> wave, float from, float to) noexcept
{
    const auto count = static_cast<std::int64_t>(wave.size());
    const auto columns = static_cast<double>(count);
    return base::smoothColumn(static_cast<double>(from) * columns, static_cast<double>(to) * columns,
                              [&](std::int64_t a, std::int64_t b)
                              {
                                  a = std::clamp<std::int64_t>(a, 0, count - 1);
                                  return base::loudest(wave, a, std::max(b, a + 1));
                              });
}
} // namespace gui::home
