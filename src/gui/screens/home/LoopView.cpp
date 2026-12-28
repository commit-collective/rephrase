#include "gui/screens/home/LoopView.h"

#include "gui/core/Control.h"
#include "gui/screens/home/WaveDraw.h"
#include "gui/theme/Theme.h"

#include <cstdio>

namespace gui::home
{
namespace
{
std::uint32_t opaque(std::uint32_t rgb, float opacity = 1) noexcept
{
    return ::gui::theme::withOpacity(0xFF000000u | rgb, opacity);
}

float beatX(float beat) noexcept
{
    return kLoopWaveBox.x + beat * kLoopBeatW;
}

void head(DrawList& dl, const LoopView& loop, const ::gui::tokens::Palette& p)
{
    const Box& box = kPageBox;
    char text[48];
    const char* hint = "PRESS THE BEAT IT STARTS ON";
    if (loop.on)
    {
        std::snprintf(text, sizeof text, "LOOP %s", loop.name.c_str());
        hint = loop.leaves  ? "LETS GO ON THE NEXT BAR"
               : loop.waits ? "STARTS WHEN IT HAS PLAYED"
                            : "A PAD MOVES THE NEAREST END";
    }
    else if (loop.in >= 0)
    {
        std::snprintf(text, sizeof text, "IN ON BEAT %d", loop.in + 1);
        hint = "PRESS THE BEAT IT ENDS ON";
    }
    else
    {
        std::snprintf(text, sizeof text, "MAIN IS NOT LOOPED");
        if (! loop.heard)
            hint = "NOTHING PLAYS ON MAIN";
    }
    const float y = box.y + kLoopExitH * 0.5f;
    float right = box.x + box.w - 2;
    if (loop.on)
    {
        const Box& exit = kLoopExitBox;
        const RectF r{exit.x, exit.y, exit.w, exit.h};
        if (loop.leaves)
            controlMark(dl, r, opaque(kLoopRgb), 2);
        else
            controlFill(dl, r, opaque(kLoopRgb));
        dl.text(exit.x + exit.w * 0.5f, y, Align::Centre, TextStyleId::Label, loop.leaves ? opaque(kLoopRgb) : p.bg,
                loop.leaves ? "KEEP LOOP" : "EXIT LOOP");
        right = exit.x - 8;
    }
    dl.text(box.x + 2, y, Align::Left, TextStyleId::Label, loop.on || loop.in >= 0 ? p.text : p.muted, text);
    dl.text(right, y, Align::Right, TextStyleId::Caption, p.muted, hint);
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

void cells(DrawList& dl, const LoopView& loop, const ::gui::tokens::Palette& p)
{
    using Cell = LoopView::Cell;
    for (int pad = 0; pad < kLoopCells; ++pad)
    {
        const Cell cell = loop.cells[static_cast<std::size_t>(pad)];
        const Box b = loopBox(pad);
        const bool lit = cell == Cell::Loop || cell == Cell::In;
        const std::uint32_t ink = lit                   ? opaque(kLoopRgb, loop.waits ? 0.6f : 1.0f)
                                  : cell == Cell::Ready ? opaque(kLoopBeatRgb, 0.3f)
                                                        : opaque(kLoopBeatRgb, 0.08f);
        controlFill(dl, {b.x + 1, b.y + 4, b.w - 2, b.h - 4}, pad == loop.head() ? p.text : ink);
        char text[16];
        std::snprintf(text, sizeof text, "%d", pad + 1);
        dl.text(b.x + b.w * 0.5f, b.y + 2 + b.h * 0.5f, Align::Centre, TextStyleId::Label,
                lit || pad == loop.head() ? p.bg
                : cell == Cell::Ready     ? p.text
                                          : p.muted,
                text);
    }
}
} // namespace

void loopPage(DrawList& dl, const HomeView& view, const UiContext& ctx)
{
    head(dl, view.loop, ctx.palette);
    wave(dl, view, ctx.palette);
    cells(dl, view.loop, ctx.palette);
}
} // namespace gui::home
