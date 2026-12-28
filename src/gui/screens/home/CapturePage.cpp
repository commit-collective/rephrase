#include "gui/screens/home/CapturePage.h"

#include "gui/core/Control.h"
#include "gui/core/FitText.h"
#include "gui/screens/home/HomeLayout.h"
#include "gui/screens/home/LaneDraw.h"
#include "gui/screens/home/LoopView.h"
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

std::string barsText(int beats)
{
    if (beats % 4 != 0)
        return std::to_string(beats) + (beats == 1 ? " BEAT" : " BEATS");
    return std::to_string(beats / 4) + (beats == 4 ? " BAR" : " BARS");
}

// The waveform with what a take keeps in red and the input's loop in orange, on the bars of the input
void wave(DrawList& dl, const HomeView& view, const UiContext& ctx)
{
    const auto& p = ctx.palette;
    const auto& v = view.capture;
    const auto& t = view.timeline;
    const RectF r = rectOf(kCaptureWave);
    const auto* lane = view.link.internal == 0 ? inputLane(t) : nullptr;
    const bool ownBeats = lane != nullptr && lane->beats;
    const Axis a = axisOf(t, r, ownBeats ? lane->intoPx : t.intoPx);
    const auto xOf = [&](float beats) { return std::clamp(a.x(beats * v.beatScale), r.x, r.x + r.w); };
    const auto region = [&](float from, float to, std::uint32_t colour)
    {
        const float x0 = xOf(from), x1 = xOf(to);
        if (x1 > x0)
            dl.fill({x0, r.y, x1 - x0, r.h}, withAlpha(colour, 0.24f));
    };
    const auto edges = [&](float from, float to, std::uint32_t colour)
    {
        for (const float beats : {from, to})
            if (const float x = a.x(beats * v.beatScale); to > from && x >= r.x && x <= r.x + r.w - 2)
                dl.fill({x, r.y, 2, r.h}, colour);
    };
    region(v.loopFrom, v.loopTo, opaque(kLoopRgb));
    region(v.from, v.to, p.danger);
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
    const float x0 = xOf(v.from), x1 = xOf(v.to);
    waveIn(dl, r);
    for (int px = 0; px < std::min(static_cast<int>(r.w), t.widthPx); ++px)
    {
        const bool before = px < t.nowPx, track = before ? fromTrack : drawn;
        if (! track && ! (before && heard))
            continue;
        const float x = r.x + static_cast<float>(px);
        const auto i = static_cast<std::size_t>(px);
        const float alpha = x >= x0 && x < x1 ? 1.0f : before ? 0.55f : 0.75f;
        waveColumn(dl, track ? lane->wave[i] : past[i], {view.waveStyle, track ? p.sync : p.text}, alpha);
    }
    edges(v.loopFrom, v.loopTo, opaque(kLoopRgb));
    edges(v.from, v.to, p.danger);
    playhead(dl, a.nowX, r.y, r.y + r.h, p.text);

    if (const char* missing = ! v.beats ? "NO BEATS" : ! v.heard ? "NO SOUND" : nullptr)
    {
        const float w = ctx.measure(TextStyleId::Heading, missing) + 2 * tk::space[4];
        const RectF sign{std::round(r.x + (r.w - w) * 0.5f), r.y + r.h * 0.5f - 18, w, 36};
        dl.fill(sign, p.bg);
        insideStroke(dl, sign, p.warn, static_cast<float>(tk::borderHairline));
        dl.text(sign.x + w * 0.5f, sign.y + sign.h * 0.5f, Align::Centre, TextStyleId::Heading, p.warn, missing);
    }
}

// LAST or NEXT: the one a pad does now is red. NEXT fills while a take records.
void key(DrawList& dl, const HomeView& view, bool last, const UiContext& ctx)
{
    const auto& p = ctx.palette;
    const auto& v = view.capture;
    const RectF r = rectOf(last ? kCaptureLast : kCaptureNext);
    const bool records = ! last && v.mark == Mark::Recording && v.beatsTotal > 0;
    const bool on = last == (v.mark == Mark::Chosen);
    const int beats = records ? v.beatsTotal : v.takeBeats;
    if (records)
    {
        const float share = std::clamp(-v.from / static_cast<float>(v.beatsTotal), 0.0f, 1.0f);
        controlFill(dl, r, withAlpha(p.danger, 0.3f));
        controlFill(dl, {r.x, r.y, std::round(r.w * share), r.h}, p.danger);
    }
    else if (on)
        controlFill(dl, r, p.danger);
    controlFrame(dl, r, on ? p.danger : p.lineStrong, static_cast<float>(tk::borderHairline));
    dl.text(r.x + r.w * 0.5f, r.y + r.h * 0.5f, Align::Centre, TextStyleId::Heading, on ? p.text : p.muted,
            (last ? "LAST " : "NEXT ") + barsText(beats));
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

void capturePage(DrawList& dl, const HomeView& view, const UiContext& ctx)
{
    wave(dl, view, ctx);
    key(dl, view, true, ctx);
    key(dl, view, false, ctx);
    for (int i = 0; i < 16; ++i)
        pad(dl, view, i, ctx);
}
} // namespace gui::home
