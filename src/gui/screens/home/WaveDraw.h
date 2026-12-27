// A waveform's column and the line where now is, as every page of HOME draws them.
#pragma once

#include "gui/render/DrawList.h"
#include "gui/screens/home/WaveInk.h"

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
// The same of a waveform in one colour
inline void solidColumn(DrawList& dl, const base::WaveLevel& c, std::uint32_t ink, float alpha)
{
    waveColumn(dl, {.level = c.level}, {WaveStyle::Solid, ink}, alpha);
}

inline void playhead(DrawList& dl, float x, float top, float bottom, std::uint32_t ink)
{
    dl.fill({x - 1, top, 2, bottom - top}, ink);
    dl.fill({x - 4, top, 8, 3}, ink);
}
} // namespace gui::home
