#include "gui/screens/home/InputWave.h"

#include "gui/screens/home/LaneDraw.h"
#include "gui/screens/home/LoopView.h"
#include "gui/screens/home/PadDraw.h"
#include "gui/screens/home/WaveDraw.h"

#include <algorithm>
#include <cstdint>
#include <span>

namespace gui::home
{
namespace
{
// The input's lane, none for Rephrase's own takes
const TimelineView::Lane* laneOf(const HomeView& view)
{
    return view.link.internal == 0 || view.link.internal == kInputLibrary ? inputLane(view.timeline) : nullptr;
}
Axis inputAxis(const HomeView& view, const RectF& r)
{
    const auto& t = view.timeline;
    const auto* lane = laneOf(view);
    const float scale = r.w / static_cast<float>(std::max(t.widthPx, 1)); // under 1 in a box smaller than the timeline
    return axisOf(t, r, (lane != nullptr && lane->beats ? lane->intoPx : t.intoPx) * scale);
}
} // namespace

float inputWaveX(const HomeView& view, const RectF& r, float beats)
{
    return std::clamp(inputAxis(view, r).x(beats * view.capture.beatScale), r.x, r.x + r.w);
}

void inputWave(DrawList& dl, const HomeView& view, const UiContext& ctx, const RectF& r, InputSpan kept, InputSpan loop,
               InputSpan other)
{
    const auto& p = ctx.palette;
    const auto& v = view.capture;
    const auto& t = view.timeline;
    const int width = static_cast<int>(r.w);
    if (width <= 0 || t.widthPx <= 0)
        return;
    const auto* lane = laneOf(view);
    const bool ownBeats = lane != nullptr && lane->beats;
    const Axis a = inputAxis(view, r);
    const auto region = [&](InputSpan s, std::uint32_t colour)
    {
        const float x0 = inputWaveX(view, r, s.from), x1 = inputWaveX(view, r, s.to);
        if (x1 > x0)
            dl.fill({x0, r.y, x1 - x0, r.h}, withAlpha(colour, 0.24f));
    };
    const auto edges = [&](InputSpan s, std::uint32_t colour, float wide)
    {
        for (const float beats : {s.from, s.to})
            if (const float x = a.x(beats * v.beatScale); s.to > s.from && x >= r.x && x <= r.x + r.w - wide)
                dl.fill({x, r.y, wide, r.h}, colour);
    };
    // Past the end of the loop, they go on from its start
    InputSpan more{};
    if (v.round && kept.to > loop.to)
    {
        more = {loop.from, loop.from + kept.to - loop.to};
        kept.to = loop.to;
    }
    region(loop, opaque(kLoopRgb));
    region(kept, p.danger);
    region(more, p.danger);
    if (v.beats)
    {
        const float phase = ownBeats ? lane->phase : t.phase;
        for (int bar = -CaptureView::kBackBars * 4; bar <= CaptureView::kAheadBars * 4; ++bar)
            if (const float x = a.x((static_cast<float>(4 * bar) - phase) * v.beatScale); x >= r.x && x < r.x + r.w)
                dl.fill({x, r.y, 1, r.h}, p.lineStrong);
    }

    // What was heard up to now, and the track's own from there. Rephrase's sound has nothing ahead.
    const bool drawn = lane != nullptr && lane->hasWave;
    const bool fromTrack = drawn && v.track;
    const auto& past = view.link.internal == kInputMain ? t.output : t.past;
    const bool heard = ! v.track;
    waveIn(dl, r);
    for (int px = 0; px < width; ++px)
    {
        const int from = px * t.widthPx / width, to = std::max((px + 1) * t.widthPx / width, from + 1);
        const bool before = from < t.nowPx, track = before ? fromTrack : drawn;
        if (! track && ! (before && heard))
            continue;
        waveColumn(dl, base::loudest(std::span<const base::WaveColumn>(track ? lane->wave : past), from, to),
                   {view.waveStyle, track ? p.sync : p.text}, 1);
    }
    edges(loop, opaque(kLoopRgb), 2);
    edges(other, withAlpha(p.danger, 0.75f), 1);
    edges(kept, p.danger, 2);
    edges(more, p.danger, 2);
    if (const float x = v.window ? a.x(v.now * v.beatScale) : a.nowX; x >= r.x && x < r.x + r.w)
        playhead(dl, x, r.y, r.y + r.h, p.text);
    if (const float x = a.x(v.phonesAt * v.beatScale); v.window && v.phones && x >= r.x && x < r.x + r.w)
        playhead(dl, x, r.y, r.y + r.h, p.cue);
}
} // namespace gui::home
