#include "gui/screens/home/LaneDraw.h"

#include "gui/screens/home/PadDraw.h"
#include "gui/screens/home/TakeShares.h"
#include "gui/screens/home/WaveDraw.h"
#include "gui/screens/home/WaveInk.h"

#include <algorithm>
#include <cmath>

namespace gui::home
{
namespace tk = ::gui::tokens;

void beatGrid(DrawList& dl, const tk::Palette& p, const TimelineView& t, const Axis& a, const RectF& r, float phase,
              std::int64_t barNow, float scale)
{
    const float right = r.x + r.w;
    scale = std::clamp(scale, 0.25f, 4.0f);
    const float first = -phase - 4.0f * std::ceil((t.backBeats / scale - phase) / 4.0f);
    for (int n = 0;; ++n)
    {
        const float bar = first + 4.0f * static_cast<float>(n);
        if (bar > t.aheadBeats / scale)
            break;
        const bool lighter = ((barNow + std::lround((bar + phase) / 4.0f)) & 1) != 0;
        const float x0 = std::max(a.x(bar * scale), r.x), x1 = std::min(a.x((bar + 4) * scale), right);
        if (lighter && x1 > x0)
            dl.fill({x0, r.y, x1 - x0, r.h}, withAlpha(p.lineStrong, 0.18f));
        for (int k = 0; k < 4; ++k)
        {
            const float x = a.x((bar + static_cast<float>(k)) * scale);
            if (x < r.x || x > right - 1)
                continue;
            const float dim = bar + static_cast<float>(k) < 0 ? 0.45f : 1.0f;
            if (k == 0)
                dl.fill({x - 1, r.y, 2, r.h}, withAlpha(p.danger, dim));
            else
                dl.fill({x, r.y, 1, r.h}, withAlpha(p.muted, 0.45f * dim));
        }
    }
}

void pastWave(DrawList& dl, const HomeView& view, const std::array<base::WaveColumn, kTimelinePx>& past,
              std::uint32_t ink, const Axis& a, const RectF& r)
{
    const int shown = std::min(static_cast<int>(a.nowX - r.x), view.timeline.nowPx);
    waveIn(dl, r);
    for (int px = 0; px < shown; ++px)
        waveColumn(dl, past[static_cast<std::size_t>(px)], {view.waveStyle, ink}, 0.85f);
}

void trackWave(DrawList& dl, const HomeView& view, const tk::Palette& p, const TimelineView::Lane& l, const Axis& a,
               const RectF& r)
{
    const auto& t = view.timeline;
    if (! l.hasWave)
        return;
    waveIn(dl, r);
    for (int px = 0; px < std::min(static_cast<int>(r.w), t.widthPx); ++px)
        waveColumn(dl, l.wave[static_cast<std::size_t>(px)], {view.waveStyle, p.sync},
                   r.x + static_cast<float>(px) < a.nowX ? 0.5f : 1.0f);
}

void spanFill(DrawList& dl, const Axis& a, const RectF& r, float from, float to, std::uint32_t colour)
{
    const float x0 = std::clamp(a.x(from), r.x, r.x + r.w), x1 = std::clamp(a.x(to), r.x, r.x + r.w);
    if (x1 > x0)
        dl.fill({x0, r.y, x1 - x0, r.h}, withAlpha(colour, 0.24f));
}

void spanEdges(DrawList& dl, const Axis& a, const RectF& r, float from, float to, std::uint32_t colour, float wide)
{
    if (to <= from)
        return;
    for (const float beats : {from, to})
        if (const float x = a.x(beats); x >= r.x && x <= r.x + r.w - wide)
            dl.fill({x, r.y, wide, r.h}, colour);
}

const TimelineView::Lane* inputLane(const TimelineView& t)
{
    for (int i = 0; i < t.laneCount; ++i)
        if (t.lanes[static_cast<std::size_t>(i)].input)
            return &t.lanes[static_cast<std::size_t>(i)];
    return nullptr;
}

RectF rectOf(const Box& b)
{
    return {b.x, b.y, b.w, b.h};
}

void waveTag(DrawList& dl, const UiContext& ctx, const RectF& r, Align side, std::string_view text,
             std::uint32_t colour)
{
    constexpr float kPad = 4;
    const float w = ctx.measure(TextStyleId::Label, text) + 2 * kPad, h = std::min(kWaveTagH, r.h);
    const float x = side == Align::Left ? r.x : r.x + r.w - w;
    dl.fill({x, r.y, w, h}, withAlpha(ctx.palette.bg, 0.7f));
    dl.text(x + kPad, r.y + h * 0.5f, Align::Left, TextStyleId::Label, colour, text);
}

void takeWave(DrawList& dl, const TakeCell& cell, std::span<const base::WaveColumn> wave, const RectF& r,
              float roundFrom, float pixelsPerRound, const WaveLook& look, float alpha)
{
    const float round = std::max(pixelsPerRound, 1.0f), column = roundShare(cell) / round;
    const auto first = static_cast<int>(std::lround(r.x)), end = static_cast<int>(std::lround(r.x + r.w));
    dl.wave(static_cast<float>(first), r.y + r.h * 0.5f, r.h * 0.5f - 1, WaveSide::Both);
    for (int px = first; px < end; ++px)
    {
        const auto x = static_cast<float>(px);
        const float start = std::round(roundFrom + std::floor((x + 0.5f - roundFrom) / round) * round);
        const float from = playedShare(cell, std::clamp((x - start) / round, 0.0f, 0.9999f));
        takeColumn(dl, wave, from, from + column, look, alpha);
    }
}
} // namespace gui::home
