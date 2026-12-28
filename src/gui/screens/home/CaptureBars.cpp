#include "gui/screens/home/CaptureBars.h"

#include "gui/core/Control.h"
#include "gui/core/FitText.h"
#include "gui/screens/home/HomeLayout.h"
#include "gui/screens/home/LaneDraw.h"
#include "gui/screens/home/PadDraw.h"
#include "gui/screens/home/WaveDraw.h"

#include <algorithm>
#include <cmath>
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

// Under the bars: which ones were chosen, how far a recording is, or what the bars are
void line(DrawList& dl, const HomeView& view, const UiContext& ctx)
{
    const auto& p = ctx.palette;
    const auto& v = view.capture;
    const float middle = kPastLineTop + kPastLineH * 0.5f;
    if (v.mark == Mark::Chosen)
    {
        const float x = beatX(std::max(v.from, 0.0f)), last = beatX(v.to - 0.001f);
        const int beats = static_cast<int>(std::lround(v.to - v.from));
        const std::string text = "THESE " + barsText(beats);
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
    if (v.mark != Mark::Recording || v.beatsTotal <= 0)
        return;
    const Box box{kPastBars.x + kPastBars.w * 0.5f, kPastLineTop, kPastBars.w * 0.5f, kPastLineH};
    const float share = std::clamp((v.to - v.from) / static_cast<float>(v.beatsTotal), 0.0f, 1.0f);
    dl.fill(rectOf(box), withAlpha(p.danger, 0.22f));
    dl.fill({box.x, box.y, std::round(box.w * share), box.h}, p.danger);
    const bool whole = v.beatsTotal % 4 == 0;
    const int at = whole ? (std::max(v.beatsDone, 1) - 1) / 4 + 1 : v.beatsDone;
    dl.text(box.x + box.w * 0.5f, middle, Align::Centre, TextStyleId::Label, p.text,
            (whole ? "BAR " : "BEAT ") + std::to_string(at) + " OF " +
                std::to_string(whole ? v.beatsTotal / 4 : v.beatsTotal));
}

// What a pad says under its number: what the target waits for, else its take's waveform
void pad(DrawList& dl, const HomeView& view, int i, const UiContext& ctx)
{
    const auto& p = ctx.palette;
    const auto& v = view.capture;
    const int n = v.firstPad + i;
    const auto& c = view.takes.cells[static_cast<std::size_t>(n)];
    const RectF r = rectOf(pastPadBox(i));
    const PadColours k = padColours(padLook(c), ctx, 0.35f);
    const bool target = n == v.target;
    if (k.fill != 0)
        controlFill(dl, r, k.fill);
    controlFrame(dl, r, target ? p.danger : k.frame, target ? static_cast<float>(tk::borderFocus) : k.frameWidth);

    const float pad2 = tk::space[2], top = r.y + 14;
    const std::string number = std::to_string(n + 1);
    dl.text(r.x + pad2, top, Align::Left, TextStyleId::Label, target ? p.text : k.text, number);
    const float nameX = r.x + pad2 + ctx.measure(TextStyleId::Label, number) + tk::space[2];
    const float room = r.x + r.w - pad2 - nameX, middle = r.y + r.h - 28;
    if (! c.name.empty())
        dl.text(nameX, top, Align::Left, TextStyleId::Caption, k.text,
                fittedName(ctx.measure, TextStyleId::Caption, c.name, room));

    const bool making = c.state == S::Armed || c.state == S::Recording || c.next != S::Empty;
    std::string text;
    std::uint32_t ink = p.text;
    if (! c.notice.empty())
    {
        text = c.notice;
        ink = p.warn;
    }
    else if (target && v.mark == Mark::Recording)
        text = std::to_string(v.beatsDone) + " / " + std::to_string(v.beatsTotal);
    else if (making)
        text = c.reading ? "READING" : c.state == S::Recording || c.next == S::Recording ? "RECORDING" : "ARMED";
    else if (target && v.mark == Mark::Chosen)
        text = "PRESS TO KEEP";
    else if (target)
        text = "PRESS TO RECORD";
    if (! text.empty())
        dl.text(r.x + r.w * 0.5f, middle, Align::Centre, TextStyleId::Caption, ink,
                fitted(ctx.measure, TextStyleId::Caption, text, r.w - 2 * pad2));
    else if (c.state == S::Playing)
    {
        const RectF wave{r.x + pad2, r.y + 28, r.w - 2 * pad2, r.h - 36};
        takeWave(dl, c, c.overview, wave, wave.x, wave.w, {view.waveStyle, c.onMain ? p.on : p.text},
                 c.onMain ? 1.0f : 0.6f);
    }
    if (n == view.takes.selected && c.state != S::Empty)
        controlMark(dl, r, p.text, 3);
    if (n == view.takes.browseTake)
        browseMark(dl, r, p);
}
} // namespace

std::string captureHint(const HomeView& view)
{
    const auto& v = view.capture;
    if (v.mark == Mark::Chosen)
        return "A PAD KEEPS THEM \xC2\xB7 TOUCH AGAIN TO LET GO";
    if (v.mark == Mark::Recording && v.target >= 0)
        return "PAD " + std::to_string(v.target + 1) + " RECORDS";
    return view.link.internal == 0 && v.beats && v.heard ? "TOUCH A BAR TO KEEP IT" : "";
}

void captureBars(DrawList& dl, const HomeView& view, const UiContext& ctx)
{
    for (int i = 0; i < CaptureView::kBars; ++i)
        bar(dl, view, i, ctx);
    line(dl, view, ctx);
    for (int i = 0; i < CaptureView::kPads; ++i)
        pad(dl, view, i, ctx);
}
} // namespace gui::home
