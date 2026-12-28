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
void inputWave(DrawList& dl, const HomeView& view, const UiContext& ctx, const RectF& r, InputSpan kept, InputSpan loop)
{
    const auto& p = ctx.palette;
    const auto& v = view.capture;
    const auto& t = view.timeline;
    const int width = static_cast<int>(r.w);
    if (width <= 0 || t.widthPx <= 0)
        return;
    const auto* lane = view.link.internal == 0 ? inputLane(t) : nullptr;
    const bool ownBeats = lane != nullptr && lane->beats;
    const float scale = r.w / static_cast<float>(t.widthPx); // under 1 in a box smaller than the timeline
    const Axis a = axisOf(t, r, (ownBeats ? lane->intoPx : t.intoPx) * scale);
    const auto xOf = [&](float beats) { return std::clamp(a.x(beats * v.beatScale), r.x, r.x + r.w); };
    const auto region = [&](InputSpan s, std::uint32_t colour)
    {
        const float x0 = xOf(s.from), x1 = xOf(s.to);
        if (x1 > x0)
            dl.fill({x0, r.y, x1 - x0, r.h}, withAlpha(colour, 0.24f));
    };
    const auto edges = [&](InputSpan s, std::uint32_t colour)
    {
        for (const float beats : {s.from, s.to})
            if (const float x = a.x(beats * v.beatScale); s.to > s.from && x >= r.x && x <= r.x + r.w - 2)
                dl.fill({x, r.y, 2, r.h}, colour);
    };
    region(loop, opaque(kLoopRgb));
    region(kept, p.danger);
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
    const bool heard = view.link.internal == 0 || view.link.internal == kInputMain;
    const float x0 = xOf(kept.from), x1 = xOf(kept.to);
    waveIn(dl, r);
    for (int px = 0; px < width; ++px)
    {
        const int from = px * t.widthPx / width, to = std::max((px + 1) * t.widthPx / width, from + 1);
        const bool before = from < t.nowPx, track = before ? fromTrack : drawn;
        if (! track && ! (before && heard))
            continue;
        const float x = r.x + static_cast<float>(px);
        const float alpha = x >= x0 && x < x1 ? 1.0f : before ? 0.55f : 0.75f;
        waveColumn(dl, base::loudest(std::span<const base::WaveColumn>(track ? lane->wave : past), from, to),
                   {view.waveStyle, track ? p.sync : p.text}, alpha);
    }
    edges(loop, opaque(kLoopRgb));
    edges(kept, p.danger);
    playhead(dl, a.nowX, r.y, r.y + r.h, p.text);
}
} // namespace gui::home
