// A waveform's column and the line where now is, as every page of HOME draws them.
#pragma once

#include "gui/render/DrawList.h"
#include "gui/screens/home/WaveInk.h"
#include "gui/theme/Theme.h"

#include <algorithm>
#include <cstdint>

namespace gui::home
{
// Which side of a box's centre line a waveform takes: both, mirrored, or one of them. Where a deck's track and LINE IN
// share a box, the track is above the line and LINE IN below: what the deck plays over what came in.
enum class Half : std::uint8_t
{
    Both,
    Up,
    Down,
};

// How a waveform is drawn: its style, and its colour where it has none of its own
struct WaveLook
{
    WaveStyle style = WaveStyle::Rgb;
    std::uint32_t plain = 0;
};

// Where a column goes: from the line at `middle`, `reach` tall at its loudest and never under `least`
struct WaveSpan
{
    float middle = 0, reach = 0;
    float least = 0.5f;
};
inline WaveSpan spanOf(const RectF& r) noexcept
{
    return {r.y + r.h * 0.5f, r.h * 0.45f};
}

// `alpha` is how bright it is drawn. The colours of a column never lie over each other, so a dim one stays pure.
inline void waveColumn(DrawList& dl, float x, const WaveSpan& at, const base::WaveColumn& c, Half half,
                       const WaveLook& look, float alpha)
{
    const auto w = waveLayers(c, look.style, look.plain);
    float h = std::max(w.layers[0].height * at.reach, at.least);
    for (std::size_t i = 0; i < w.count; ++i)
    {
        const float inner = i + 1 < w.count ? w.layers[i + 1].height * at.reach : 0;
        const std::uint32_t ink = theme::withOpacity(w.layers[i].ink, alpha);
        if (half == Half::Both && inner <= 0)
            dl.fill({x, at.middle - h, 1, 2 * h}, ink);
        else if (h > inner)
        {
            if (half != Half::Down)
                dl.fill({x, at.middle - h, 1, h - inner}, ink);
            if (half != Half::Up)
                dl.fill({x, at.middle + inner, 1, h - inner}, ink);
        }
        if (inner <= 0)
            break;
        h = inner;
    }
}

inline void playhead(DrawList& dl, float x, float top, float bottom, std::uint32_t ink)
{
    dl.fill({x - 1, top, 2, bottom - top}, ink);
    dl.fill({x - 4, top, 8, 3}, ink);
}
} // namespace gui::home
