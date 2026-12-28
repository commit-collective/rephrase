#include "gui/screens/home/CaptureBars.h"

#include "gui/core/Control.h"
#include "gui/core/FitText.h"
#include "gui/screens/home/HomeLayout.h"
#include "gui/screens/home/LaneDraw.h"
#include "gui/screens/home/PadDraw.h"
#include "gui/screens/home/WaveDraw.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <string>

namespace gui::home
{
namespace
{
namespace tk = ::gui::tokens;
using Mark = CaptureView::Mark;
using S = TakeCell::State;

// Where a beat stands across the bars. The gap between two bars belongs to neither.
float beatX(float beats)
{
    const float bar = std::clamp(std::floor(beats / 4), 0.0f, static_cast<float>(CaptureView::kBars - 1));
    return kPastBars.x + bar * kPastBarPitch + (beats / 4 - bar) * (kPastBarPitch - kPastBarGap);
}

std::string barsText(int beats)
{
    if (beats % 4 != 0)
        return std::to_string(beats) + (beats == 1 ? " BEAT" : " BEATS");
    return std::to_string(beats / 4) + (beats == 4 ? " BAR" : " BARS");
}

int chosenBeats(const CaptureView& v)
{
    return static_cast<int>(std::lround(v.to - v.from));
}

void bar(DrawList& dl, const HomeView& view, int i, const UiContext& ctx)
{
    const auto& v = view.capture;
    const auto& p = ctx.palette;
    const auto& b = v.bars[static_cast<std::size_t>(i)];
    const RectF r = rectOf(pastBarBox(i));
    const auto first = static_cast<float>(4 * i);
    const float from = std::max(v.from, first), to = std::min(v.to, first + 4);
    const bool marked = v.mark != Mark::None && to > from;
    dl.fill(r, p.unlit);
    if (marked)
        dl.fill({beatX(from), r.y, (to - from) / 4 * r.w, r.h}, withAlpha(p.danger, 0.22f));
    for (int beat = 1; beat < 4; ++beat)
        dl.fill({std::round(r.x + r.w * static_cast<float>(beat) / 4), r.y + 24, 1, r.h - 24}, p.line);

    const int back = CaptureView::kBars - 1 - i;
    dl.text(r.x + tk::space[2], r.y + 13, Align::Left, TextStyleId::Caption, back == 0 || marked ? p.text : p.muted,
            back == 0 ? "NOW" : "-" + std::to_string(back));
    if (b.known)
    {
        waveIn(dl, {r.x + 1, r.y + 28, static_cast<float>(CaptureView::kWavePx), r.h - 34});
        for (int px = 0; px < CaptureView::kWavePx; ++px)
        {
            const float at = first + 4 * static_cast<float>(px) / static_cast<float>(CaptureView::kWavePx);
            const bool in = marked && at >= from && at < to;
            waveColumn(dl, b.wave[static_cast<std::size_t>(px)], {view.waveStyle, in ? p.danger : p.text},
                       in ? 1.0f : 0.6f);
        }
        if (back == 0)
            playhead(dl, std::round(r.x + 1 + b.share * static_cast<float>(CaptureView::kWavePx)), r.y + 24, r.y + r.h,
                     p.text);
    }
    insideStroke(dl, r, marked ? p.danger : p.line, static_cast<float>(tk::borderHairline));
}

// Under the bars: which ones were chosen, or what the bars are
void line(DrawList& dl, const HomeView& view, const UiContext& ctx)
{
    const auto& p = ctx.palette;
    const auto& v = view.capture;
    const float middle = kPastLineTop + kPastLineH * 0.5f;
    if (v.mark == Mark::Chosen)
    {
        const float x = beatX(std::max(v.from, 0.0f)), last = beatX(v.to - 0.001f);
        const std::string text = "THESE " + barsText(chosenBeats(v));
        const float w = std::max(last - x, 0.0f), textW = ctx.measure(TextStyleId::Label, text);
        dl.fill({x, kPastLineTop, w, kPastLineH}, p.danger);
        if (textW + 2 * tk::space[1] <= w)
            dl.text(x + w * 0.5f, middle, Align::Centre, TextStyleId::Label, p.text, text);
        return;
    }
    const char* missing = ! v.beats ? "NO BEATS FROM THE INPUT" : ! v.heard ? "NO SOUND FROM THE INPUT" : nullptr;
    const auto& link = view.link;
    const std::string from = link.internal != 0   ? inputText(link.internal)
                             : link.followed != 0 ? "DECK " + std::to_string(link.followed)
                                                  : std::string("LINE IN");
    dl.text(kPastBars.x, middle, Align::Left, TextStyleId::Label, missing != nullptr ? p.warn : p.muted,
            missing != nullptr ? std::string(missing)
                               : "THE LAST " + std::to_string(CaptureView::kBars) + " BARS OF " + from);
}

// What a pad press does now, in lines from the top: the first ones large
struct Tells
{
    std::array<std::string, 4> lines{};
    int large = 2; // how many of them
};
Tells tells(const HomeView& view)
{
    const auto& v = view.capture;
    const auto& cells = view.takes.cells;
    const auto padText = [](std::ptrdiff_t i) { return "PAD " + std::to_string(i + 1); };
    const std::string length = barsText(v.mark == Mark::Chosen ? chosenBeats(v) : v.takeBeats);
    const std::string replace = "SHIFT + PAD REPLACES A TAKE";
    const bool past = view.link.internal == 0; // Rephrase's own sound is not kept
    if (view.shift)
        return {{"TAP A TAKE: REPLACE IT", "HOLD IT 1 S: DELETE IT", "HOLD IT + FREE PAD: COPY IT",
                 past ? "FREE PAD: KEEP LAST " + length : ""},
                0};
    if (v.mark == Mark::Recording && v.target >= 0 && v.beatsTotal > 0)
    {
        const bool whole = v.beatsTotal % 4 == 0;
        const int at = whole ? (std::max(v.beatsDone, 1) - 1) / 4 + 1 : v.beatsDone;
        return {{padText(v.target) + " RECORDING", (whole ? "BAR " : "BEAT ") + std::to_string(at) + " OF " +
                                                       std::to_string(whole ? v.beatsTotal / 4 : v.beatsTotal)}};
    }
    const auto armed =
        std::find_if(cells.begin(), cells.end(), [](const TakeCell& c) { return padLook(c) == PadLook::Armed; });
    if (armed != cells.end())
        return {{padText(armed - cells.begin()) + " ARMED", "RECORDS " + length, "PRESS IT AGAIN TO CANCEL"}};
    const std::string rec = v.target >= 0 ? "REC USES " + padText(v.target) : "";
    if (std::none_of(cells.begin(), cells.end(), [](const TakeCell& c) { return c.state == S::Empty; }))
        return {{"NO FREE PAD", "", replace, rec}, 1};
    return {{"PRESS ANY FREE PAD", (v.mark == Mark::Chosen ? "TO KEEP " : "TO RECORD ") + length, replace, rec}};
}

void tellsBox(DrawList& dl, const HomeView& view, const UiContext& ctx)
{
    const auto& p = ctx.palette;
    const auto& v = view.capture;
    const RectF r = rectOf(kPastTells);
    dl.fill(r, p.surface);
    insideStroke(dl, r, p.line, static_cast<float>(tk::borderHairline));
    const Tells t = tells(view);
    const float x = r.x + tk::space[3], room = r.w - 2 * tk::space[3], pitch = r.h / 4;
    for (int i = 0; i < 4; ++i)
    {
        const bool large = i < t.large;
        const TextStyleId style = large ? TextStyleId::Heading : TextStyleId::Label;
        dl.text(x, r.y + pitch * (static_cast<float>(i) + 0.5f), Align::Left, style,
                large || view.shift ? p.text : p.muted,
                fitted(ctx.measure, style, t.lines[static_cast<std::size_t>(i)], room));
    }
    if (view.shift || v.mark != Mark::Recording || v.beatsTotal <= 0)
        return;
    const float share = std::clamp((v.to - v.from) / static_cast<float>(v.beatsTotal), 0.0f, 1.0f);
    const RectF along{x, r.y + pitch * 2.5f, room, pitch * 0.6f};
    dl.fill(along, withAlpha(p.danger, 0.22f));
    dl.fill({along.x, along.y, std::round(along.w * share), along.h}, p.danger);
}

// A pad as it lies on the unit: its number, then its take or what it is doing. A red frame is one a press records on.
void pad(DrawList& dl, const HomeView& view, int i, const UiContext& ctx)
{
    const auto& p = ctx.palette;
    const auto& v = view.capture;
    const auto& c = view.takes.cells[static_cast<std::size_t>(i)];
    const RectF r = rectOf(pastPadBox(i));
    const PadLook look = padLook(c);
    const PadColours k = padColours(look, ctx, 0.35f);
    const bool empty = look == PadLook::Empty, whole = c.state == S::Playing && c.next == S::Empty;
    const bool deleting = whole && i == v.held, records = empty || (view.shift && whole);
    if (k.fill != 0)
        controlFill(dl, r, k.fill);
    if (deleting)
        controlFill(dl, {r.x, r.y, std::round(r.w * v.heldShare), r.h}, withAlpha(p.danger, 0.8f));
    controlFrame(dl, r, records ? withAlpha(p.danger, empty ? 0.6f : 1.0f) : k.frame, k.frameWidth);

    const float inset = tk::space[2], middle = r.y + r.h * 0.5f;
    const std::string number = std::to_string(i + 1);
    dl.text(r.x + inset, middle, Align::Left, TextStyleId::Label, deleting ? p.text : k.text, number);
    const float x = r.x + inset + ctx.measure(TextStyleId::Label, "16") + tk::space[2];
    const float room = r.x + r.w - inset - x;

    std::string text = c.title.empty() ? c.name : c.title;
    std::uint32_t ink = k.text;
    if (deleting)
    {
        text = v.heldShare < 1 ? "DELETE" : "LET GO";
        ink = p.text;
    }
    else if (! c.notice.empty())
    {
        text = c.notice;
        ink = p.warn;
    }
    else if (look == PadLook::Recording)
        text = i == v.target && v.beatsTotal > 0 ? std::to_string(v.beatsDone) + " / " + std::to_string(v.beatsTotal)
                                                 : "RECORDING";
    else if (look == PadLook::Armed)
        text = c.reading ? "READING" : "ARMED";
    else if (view.shift && whole)
    {
        text = "REPLACE";
        ink = p.text;
    }
    if (! text.empty())
        dl.text(x, middle, Align::Left, TextStyleId::Label, ink,
                fittedName(ctx.measure, TextStyleId::Label, text, room));
    if (i == view.takes.selected && c.state != S::Empty)
        selectedMark(dl, r, p);
    if (i == view.takes.browseTake)
        browseMark(dl, r, p);
}
} // namespace

std::string captureHint(const HomeView& view)
{
    const auto& v = view.capture;
    if (v.mark == Mark::Chosen)
        return "TOUCH AGAIN TO LET GO";
    return v.mark == Mark::None && view.link.internal == 0 && v.beats && v.heard ? "TOUCH A BAR TO KEEP IT" : "";
}

void captureBars(DrawList& dl, const HomeView& view, const UiContext& ctx)
{
    for (int i = 0; i < CaptureView::kBars; ++i)
        bar(dl, view, i, ctx);
    line(dl, view, ctx);
    tellsBox(dl, view, ctx);
    for (int i = 0; i < 16; ++i)
        pad(dl, view, i, ctx);
}
} // namespace gui::home
