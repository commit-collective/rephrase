// A waveform's column and the line where now is, as every page of HOME draws them.
#pragma once

#include "gui/core/Widget.h"
#include "gui/render/DrawList.h"
#include "gui/screens/home/WaveInk.h"

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace gui::home
{
// How a waveform is drawn: its style, and its colour where it has none of its own
struct WaveLook
{
    WaveStyle style = WaveStyle::Rgb;
    std::uint32_t plain = 0;
};

// How bright a whole take is behind the stems of it that are heard
inline constexpr float kWaveBehind = 0.22f;

// A waveform across `r` from its left edge, on the box's centre line. Where a deck's track and LINE IN share a box, the
// track is above the line and LINE IN below: what the deck plays over what came in. waveColumn() adds its pixels.
inline void waveIn(DrawList& dl, const RectF& r, WaveSide side = WaveSide::Both)
{
    dl.wave(r.x, r.y + r.h * 0.5f, r.h * 0.45f, side);
}
// The waveform's next pixel. `alpha` is how bright it is drawn.
inline void waveColumn(DrawList& dl, const base::WaveColumn& c, const WaveLook& look, float alpha)
{
    auto bar = waveBar(c, look.style, look.plain);
    bar.alpha = base::nearest(alpha * 255);
    dl.waveBar(bar);
}
// The same for a take's part from `from` to `to`, shares of it. One colour needs no bands, which are slower to gather.
inline void takeColumn(DrawList& dl, std::span<const base::WaveColumn> wave, float from, float to, const WaveLook& look,
                       float alpha)
{
    if (look.style == WaveStyle::Solid)
        waveColumn(dl, {.level = takePart<base::WaveLevel>(wave, from, to).level}, look, alpha);
    else
        waveColumn(dl, takePart(wave, from, to), look, alpha);
}

inline void playhead(DrawList& dl, float x, float top, float bottom, std::uint32_t ink)
{
    dl.fill({x - 1, top, 2, bottom - top}, ink);
    dl.fill({x - 3, top, 6, 3}, ink);
}

// The playhead at a share of a waveform's box, kept inside it
inline void playheadIn(DrawList& dl, const RectF& r, float share, std::uint32_t ink)
{
    const float x = std::round(r.x + std::clamp(share, 0.0f, 1.0f) * r.w);
    playhead(dl, std::clamp(x, r.x + 1, r.x + r.w - 1), r.y, r.y + r.h, ink);
}

// A label in the top right corner of a waveform, on its own background, left of `right`. Gives where the next one goes.
inline float cornerLabel(DrawList& dl, const UiContext& ctx, float right, float top, const char* text,
                         std::uint32_t ink)
{
    const float w = ctx.measure(TextStyleId::Label, text) + 8;
    dl.fill({right - w, top, w, 18}, ctx.palette.bg);
    dl.text(right - 4, top + 9, Align::Right, TextStyleId::Label, ink, text);
    return right - w;
}
} // namespace gui::home
