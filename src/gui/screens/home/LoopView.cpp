#include "gui/screens/home/LoopView.h"
#include "gui/screens/home/PadDraw.h"

#include "gui/core/Control.h"
#include "gui/screens/home/WaveDraw.h"
#include "gui/theme/Theme.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>

namespace gui::home
{
namespace
{
float beatX(float beat) noexcept
{
    return kLoopWaveBox.x + beat * kLoopBeatW;
}

// What a press does now, or why there is no loop
std::string hintOf(const LoopView& loop)
{
    char text[96];
    if (loop.on && loop.leaves)
    {
        const int beats = std::max(static_cast<int>(std::ceil(loop.beatsLeft)), 1);
        std::snprintf(text, sizeof text, "LETS GO IN %d %s", beats, beats == 1 ? "BEAT" : "BEATS");
        return text;
    }
    if (loop.on && loop.waits)
        return "STARTS WHEN IT HAS PLAYED";
    if (loop.on)
    {
        const int first = static_cast<int>(loop.from) + 1, last = static_cast<int>(std::ceil(loop.to));
        std::snprintf(text, sizeof text, last > first ? "FROM BEAT %d TO %d" : "ON BEAT %d", first, last);
        return text;
    }
    if (loop.in >= 0)
        return "PRESS THE BEAT IT ENDS ON";
    if (! loop.heard)
        return "NOTHING PLAYS ON MAIN";
    return "PRESS THE BEAT IT STARTS ON, OR BAR 4 FOR THE LAST " + loop.name;
}

void head(DrawList& dl, const HomeView& view, const UiContext& ctx)
{
    const LoopView& loop = view.loop;
    const auto& p = ctx.palette;
    const Box& exit = kLoopExitBox;
    const float y = exit.y + exit.h * 0.5f;
    char in[24];
    std::snprintf(in, sizeof in, "IN ON BEAT %d", loop.in + 1);
    const std::string state = loop.on ? loop.name : loop.in >= 0 ? in : "OFF";
    dl.text(kLoopWaveBox.x, y, Align::Left, TextStyleId::Heading, p.text, "LOOP");
    dl.text(kLoopWaveBox.x + ctx.measure(TextStyleId::Heading, "LOOP") + 12, y, Align::Left, TextStyleId::Heading,
            loop.on || loop.in >= 0 ? opaque(kLoopRgb) : p.muted, state);
    float right = kLoopWaveBox.x + kLoopWaveBox.w;
    if (loop.on)
    {
        const RectF r{exit.x, exit.y, exit.w, exit.h};
        if (loop.leaves)
            controlMark(dl, r, opaque(kLoopRgb), 2);
        else
            controlFill(dl, r, opaque(kLoopRgb));
        dl.text(exit.x + exit.w * 0.5f, y, Align::Centre, TextStyleId::HeadingS, loop.leaves ? opaque(kLoopRgb) : p.bg,
                loop.leaves ? "KEEP LOOP" : "EXIT LOOP");
        right = exit.x - 30;
    }
    if (! view.note.empty())
        dl.text(right, y, Align::Right, TextStyleId::Label, p.warn, view.note);
    else
        dl.text(right, y, Align::Right, TextStyleId::Label, loop.leaves ? opaque(kLoopRgb) : p.muted, hintOf(loop));
}

void wave(DrawList& dl, const HomeView& view, const ::gui::tokens::Palette& p)
{
    const LoopView& loop = view.loop;
    const Box& box = kLoopWaveBox;
    const RectF r{box.x, box.y, box.w, box.h};
    dl.fill(r, p.unlit);
    for (int beat = 0; beat < kLoopCells; ++beat) // as the timeline's: every other bar lighter, the downbeats red
    {
        const float x = beatX(static_cast<float>(beat));
        const bool bar = beat % 4 == 0;
        if (bar && beat % 8 != 0)
            dl.fill({x, r.y, 4 * kLoopBeatW, r.h}, ::gui::theme::withOpacity(p.lineStrong, 0.18f));
        dl.fill({x, r.y, bar ? 2.0f : 1.0f, r.h}, ::gui::theme::withOpacity(bar ? p.danger : p.muted, bar ? 1 : 0.45f));
    }
    const float from = beatX(loop.from), to = beatX(loop.to), now = beatX(loop.beat);
    if (loop.on)
        dl.fill({from, r.y, to - from, r.h}, opaque(kLoopRgb, 0.22f));
    waveIn(dl, r);
    for (int i = 0; i < static_cast<int>(r.w); ++i)
    {
        const float x = r.x + static_cast<float>(i);
        const float at = static_cast<float>(i) / r.w;
        const bool in = loop.on && x >= from && x < to;
        const bool dim = loop.loopBeat >= 0 ? ! in : x >= now; // not heard now, or from the round before
        waveColumn(dl, takePart(loop.wave, at, at + 1 / r.w), {view.waveStyle, p.on}, dim ? 0.35f : 0.85f);
    }
    if (loop.on)
        for (const float x : {from, to - 2})
            dl.fill({x, r.y, 2, r.h}, opaque(kLoopRgb));
    else if (loop.in >= 0)
        dl.fill({beatX(static_cast<float>(loop.in)), r.y, 2, r.h}, opaque(kLoopRgb));
    if (loop.loopBeat >= 0)
    {
        dl.fill({now - 1, r.y, 2, r.h}, ::gui::theme::withOpacity(p.text, 0.4f));
        playhead(dl, beatX(loop.loopBeat), r.y, r.y + r.h, p.text);
    }
    else if (loop.heard)
        playhead(dl, now, r.y, r.y + r.h, p.text);
}

void keys(DrawList& dl, const LoopView& loop, const ::gui::tokens::Palette& p)
{
    using Cell = LoopView::Cell;
    const std::uint32_t orange = opaque(kLoopRgb);
    for (int pad = 0; pad < kLoopCells; ++pad)
    {
        const Cell cell = loop.cells[static_cast<std::size_t>(pad)];
        const Box b = loopBox(pad);
        const RectF r{b.x, b.y, b.w, b.h};
        const bool lit = cell == Cell::Loop || cell == Cell::In;
        const bool full = lit && ! loop.leaves && ! loop.waits; // waiting to start or to let go, it is only tinted
        controlFill(dl, r, full ? orange : lit ? opaque(kLoopRgb, 0.22f) : p.unlit);
        if (pad == loop.head())
            controlMark(dl, r, p.text, 2);
        else if (! full)
            controlFrame(dl, r, lit ? orange : pad % 4 == 0 ? p.muted : p.lineStrong, 1);
        char text[16];
        std::snprintf(text, sizeof text, "%d", pad + 1);
        dl.text(b.x + b.w * 0.5f, b.y + b.h * 0.5f, Align::Centre, TextStyleId::HeadingS,
                full                  ? p.bg
                : lit                 ? orange
                : cell == Cell::Ready ? p.text
                                      : p.muted,
                text);
    }
}
} // namespace

std::uint32_t takeHeadInk(const HomeView& view, const ::gui::tokens::Palette& p)
{
    return view.loop.over() ? opaque(kLoopRgb, 0.7f) : p.text;
}

void loopView(DrawList& dl, const HomeView& view, const UiContext& ctx)
{
    head(dl, view, ctx);
    wave(dl, view, ctx.palette);
    keys(dl, view.loop, ctx.palette);
}
} // namespace gui::home
