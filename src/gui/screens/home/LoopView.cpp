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
    if (loop.on && loop.changes)
        return "CHANGES WHEN IT HAS PLAYED";
    if (loop.on)
    {
        const int first = static_cast<int>(loop.askedFrom) + 1, last = static_cast<int>(std::ceil(loop.askedTo));
        std::snprintf(text, sizeof text, last > first ? "FROM BEAT %d TO %d" : "ON BEAT %d", first, last);
        return text;
    }
    if (loop.in >= 0)
        return "PRESS THE BEAT IT ENDS ON";
    if (! loop.heard)
        return "NOTHING PLAYS ON MAIN";
    return "PRESS THE BEAT IT STARTS ON";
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
        const bool full = ! loop.leaves || loop.firstHalf();
        if (full)
            controlFill(dl, r, opaque(kLoopRgb));
        else
            controlFrame(dl, r, opaque(kLoopRgb), 2);
        dl.text(exit.x + exit.w * 0.5f, y, Align::Centre, TextStyleId::HeadingS, full ? p.bg : opaque(kLoopRgb),
                "EXIT LOOP");
        right = exit.x - 30;
    }
    if (! view.note.empty())
        dl.text(right, y, Align::Right, TextStyleId::BodyStrong, p.warn, view.note);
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
    const float from = beatX(loop.askedFrom), to = beatX(loop.askedTo), now = beatX(loop.beat);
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
        playhead(dl, now, r.y, r.y + r.h, p.text);
        const float at = beatX(loop.loopBeat);
        dl.fill({at - 3, r.y, 6, r.h}, p.bg); // an edge, since a waveform can be orange too
        playhead(dl, at, r.y, r.y + r.h, opaque(kLoopRgb));
    }
    else if (loop.heard)
        playhead(dl, now, r.y, r.y + r.h, p.text);
}

// A key has its pad's colours, but gray where the lamp is blue, as a stopped take is
void keys(DrawList& dl, const LoopView& loop, const UiContext& ctx)
{
    using Look = LoopView::Look;
    const auto& p = ctx.palette;
    const bool flash = ::gui::theme::blinkOn(ctx.nowMs, ::gui::tokens::motionBlinkFastMs);
    const std::uint32_t orange = opaque(kLoopRgb);
    for (int pad = 0; pad < kLoopCells; ++pad)
    {
        const Look look = loop.look(pad);
        const Box b = loopBox(pad);
        const RectF r{b.x, b.y, b.w, b.h};
        const bool head = look == Look::Main || look == Look::Heard;
        const bool inLoop = look == Look::Loop || (look == Look::Waits && flash);
        controlFill(dl, r,
                    look == Look::Main    ? p.text
                    : look == Look::Heard ? orange
                    : inLoop              ? opaque(kLoopRgb, 0.22f)
                                          : p.unlit);
        if (! head)
            controlFrame(dl, r, inLoop ? orange : pad % 4 == 0 ? p.muted : p.lineStrong, 1);
        char text[16];
        std::snprintf(text, sizeof text, "%d", pad + 1);
        dl.text(b.x + b.w * 0.5f, b.y + b.h * 0.5f, Align::Centre, TextStyleId::HeadingS,
                head                                        ? p.bg
                : look == Look::Loop || look == Look::Waits ? orange
                : look == Look::Ready                       ? p.text
                                                            : p.muted,
                text);
    }
}
} // namespace

std::uint32_t takeHeadInk(const HomeView& view, const ::gui::tokens::Palette& p)
{
    return view.loop.over() ? opaque(kLoopRgb, 0.7f) : p.text;
}

namespace
{
constexpr float kTagPad = 4, kTagH = 14;

std::string deckLoopText(std::uint32_t beats)
{
    return beats == 0 ? "LOOP" : "LOOP " + std::to_string(beats);
}
} // namespace

float deckLoopTagWidth(const UiContext& ctx, std::uint32_t beats)
{
    return std::round(ctx.measure(TextStyleId::Label, deckLoopText(beats))) + 2 * kTagPad;
}

void deckLoopTag(DrawList& dl, const UiContext& ctx, float left, float middle, std::uint32_t beats)
{
    const float x = std::round(left);
    dl.fill({x, std::round(middle - kTagH / 2), deckLoopTagWidth(ctx, beats), kTagH}, opaque(kLoopRgb));
    dl.text(x + kTagPad, middle, Align::Left, TextStyleId::Label, ctx.palette.bg, deckLoopText(beats));
}

void deckLoopStack(DrawList& dl, const UiContext& ctx, float right, float middle, std::uint32_t beats)
{
    const float w = deckLoopTagWidth(ctx, 0), h = beats == 0 ? kTagH : 2 * kTagH - 2;
    const float x = std::round(right - w), top = std::round(middle - h / 2);
    dl.fill({x, top, w, h}, opaque(kLoopRgb));
    dl.text(x + w / 2, top + kTagH / 2, Align::Centre, TextStyleId::Label, ctx.palette.bg, deckLoopText(0));
    if (beats != 0)
        dl.text(x + w / 2, top + h - kTagH / 2, Align::Centre, TextStyleId::Label, ctx.palette.bg,
                std::to_string(beats));
}

void loopView(DrawList& dl, const HomeView& view, const UiContext& ctx)
{
    head(dl, view, ctx);
    wave(dl, view, ctx.palette);
    keys(dl, view.loop, ctx);
}
} // namespace gui::home
