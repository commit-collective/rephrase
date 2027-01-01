#include "gui/screens/home/WholeTake.h"

#include "gui/screens/home/TakeShares.h"
#include "gui/screens/home/WaveDraw.h"
#include "gui/theme/Theme.h"

#include <algorithm>
#include <cmath>

namespace gui::home
{
void markerLine(DrawList& dl, const UiContext& ctx, float x, float y, float h, float beats, float opacity)
{
    const bool onBeat = std::fabs(beats - std::round(beats)) < 0.01f;
    dl.fill({std::round(x), y, 1, h}, ::gui::theme::withOpacity(ctx.palette.text, (onBeat ? 0.6f : 0.3f) * opacity));
}

void wholeTake(DrawList& dl, const UiContext& ctx, const TakeCell& c, std::span<const base::WaveColumn> wave,
               const RectF& r, WaveStyle style, float lineBeats, std::uint32_t headInk,
               std::span<const base::WaveColumn> behind)
{
    const auto& p = ctx.palette;
    const std::uint32_t colour = c.onMain ? p.on : p.text;
    const float share = roundShare(c), start = wrapShare(c.roundStart);
    const auto shade = [&](float from, float to)
    { dl.fill({r.x + from * r.w, r.y, (to - from) * r.w, r.h}, ::gui::theme::withOpacity(colour, 0.16f)); };
    shade(share >= 1 ? 0 : start, std::min(share >= 1 ? 1 : start + share, 1.0f));
    if (share < 1 && start + share > 1) // over the take's end
        shade(0, start + share - 1);
    const auto draw = [&](std::span<const base::WaveColumn> columns, const WaveLook& look, float alpha)
    {
        dl.wave(r.x, r.y + r.h * 0.5f, r.h * 0.5f - 2, WaveSide::Both);
        for (int i = 0; static_cast<float>(i) < r.w; ++i)
        {
            const float at = (static_cast<float>(i) + 0.5f) / r.w;
            const float into = wrapShare(at - start);
            const bool in = share >= 1 || into < share;
            const float from = in ? playedShare(c, into / share) : at;
            takeColumn(dl, columns, from, from + 1 / r.w, look, in ? alpha : 0.3f * alpha);
        }
    };
    if (! behind.empty())
        draw(behind, {WaveStyle::Solid, p.text}, kWaveBehind);
    draw(wave, {style, colour}, 1);
    // The slices' markers or the steps, from the loop's start. A long take shows every second one, or fewer.
    constexpr float kGridMin = 7; // the least room between two lines
    const float beats = static_cast<float>(c.beats);
    float step = lineBeats;
    while (step > 0 && step < beats && step * r.w / beats < kGridMin)
        step *= 2;
    for (int i = 0; step > 0 && static_cast<float>(i) * step < beats - 0.001f; ++i)
    {
        const float beat = static_cast<float>(i) * step;
        markerLine(dl, ctx, r.x + wrapShare(start + beat / beats) * r.w, r.y, r.h, beat, 0.6f);
    }
    const auto mark = [&](float at)
    { dl.fill({std::min(std::round(r.x + at * r.w), r.x + r.w - 2), r.y, 2, r.h}, p.text); };
    if (share < 1)
    {
        const float end = start + share;
        mark(start);
        mark(end > 1.001f ? end - 1 : end);
    }
    if (showsPlace(c))
        playheadIn(dl, r, wrapShare(start + std::clamp(c.progress, 0.0f, 1.0f) * share), headInk);
}
} // namespace gui::home
