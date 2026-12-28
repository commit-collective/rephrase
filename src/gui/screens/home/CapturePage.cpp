#include "gui/screens/home/CapturePage.h"

#include "gui/core/Control.h"
#include "gui/core/FitText.h"
#include "gui/screens/home/HomeLayout.h"
#include "gui/screens/home/InputWave.h"
#include "gui/screens/home/LaneDraw.h"
#include "gui/screens/home/PadDraw.h"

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

// The waveform, and what is missing to record from it
void wave(DrawList& dl, const HomeView& view, const UiContext& ctx)
{
    const auto& p = ctx.palette;
    const auto& v = view.capture;
    const RectF r = rectOf(kCaptureWave);
    inputWave(dl, view, ctx, r, {v.from, v.to}, {v.loopFrom, v.loopTo});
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
