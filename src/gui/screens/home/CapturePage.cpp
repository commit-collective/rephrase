#include "gui/screens/home/CapturePage.h"

#include "gui/core/Control.h"
#include "gui/core/FitText.h"
#include "gui/screens/home/InputWave.h"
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

std::string barsText(int beats)
{
    if (beats % 4 != 0)
        return std::to_string(beats) + (beats == 1 ? " BEAT" : " BEATS");
    return std::to_string(beats / 4) + (beats == 4 ? " BAR" : " BARS");
}

RectF waveBox(const CaptureView& v)
{
    return rectOf(v.window ? kWindowWave : kCaptureWave);
}

// The whole track, with the window, the deck and PHONES in it
void wholeTrack(DrawList& dl, const HomeView& view, const UiContext& ctx)
{
    const auto& p = ctx.palette;
    const auto& v = view.capture;
    const RectF r = rectOf(kWholeTrack);
    const float from = std::round(r.x + v.wholeFrom * r.w), to = std::round(r.x + v.wholeTo * r.w);
    dl.fill(r, p.surface);
    dl.wave(r.x, r.y + r.h * 0.5f, r.h * 0.5f - 1, WaveSide::Both);
    for (std::size_t i = 0; i < v.whole.size(); ++i)
    {
        const float x = r.x + static_cast<float>(i);
        waveColumn(dl, v.whole[i], {view.waveStyle, p.sync}, x >= from && x < to ? 1.0f : 0.5f);
    }
    insideStroke(dl, {from, r.y, std::max(to - from, 4.0f), r.h}, p.danger, 2);
    const auto head = [&](float share, std::uint32_t colour)
    { playhead(dl, std::min(r.x + share * r.w, r.x + r.w - 2), r.y, r.y + r.h, colour); };
    head(v.wholeNow, p.text);
    if (v.phones)
        head(v.wholePhones, p.cue);
}

// The waveform, and what is missing to record from it
void wave(DrawList& dl, const HomeView& view, const UiContext& ctx)
{
    const auto& p = ctx.palette;
    const auto& v = view.capture;
    const RectF r = waveBox(v);
    inputWave(dl, view, ctx, r, {v.kept.from, v.kept.to}, {v.loopFrom, v.loopTo}, {v.other.from, v.other.to});
    if (const std::string_view missing = ! v.missing.empty() ? std::string_view{v.missing}
                                         : ! v.beats         ? "NO BEATS"
                                         : ! v.heard         ? "NO SOUND"
                                                             : "";
        ! missing.empty())
    {
        const float w = ctx.measure(TextStyleId::Heading, missing) + 2 * tk::space[4];
        const RectF sign{std::round(r.x + (r.w - w) * 0.5f), r.y + r.h * 0.5f - 18, w, 36};
        dl.fill(sign, p.bg);
        insideStroke(dl, sign, p.warn, static_cast<float>(tk::borderHairline));
        dl.text(sign.x + w * 0.5f, sign.y + sign.h * 0.5f, Align::Centre, TextStyleId::Heading, p.warn, missing);
    }
}

constexpr float kTagW = 144, kCountW = 76, kTagH = 26, kShiftW = 48;

std::string doneText(const CaptureView& v)
{
    return std::to_string(v.beatsDone) + " / " + std::to_string(v.beatsTotal);
}
std::string tagText(const CaptureView& v, const CaptureView::Bars& bars)
{
    if (bars.mark == Mark::Recording)
        return doneText(v);
    if (bars.mark == Mark::Window)
        return barsText(v.takeBeats);
    // Bars picked further back are not the last ones
    const char* which = bars.mark == Mark::Coming ? "NEXT " : bars.recent() ? "LAST " : "PAST ";
    return which + barsText(v.takeBeats);
}
// The bars that just played are a SHIFT away
bool needsShift(const CaptureView& v, const CaptureView::Bars& bars)
{
    return &bars == &v.other && bars.mark == Mark::Chosen;
}

// The name over some bars: filled for what a pad does now, an outline for the other. It fills along the bars while a
// take records.
void tag(DrawList& dl, const HomeView& view, const CaptureView::Bars& bars, const UiContext& ctx)
{
    if (! bars.shown())
        return;
    const auto& p = ctx.palette;
    const auto& v = view.capture;
    const bool now = &bars == &v.kept;
    const RectF r = rectOf(captureTagBox(view, bars));
    const float middle = r.y + r.h * 0.5f;
    if (now && bars.mark == Mark::Recording)
    {
        const RectF wave = waveBox(v);
        const float end = std::max(inputWaveX(view, wave, bars.to), r.x + r.w);
        const float done = std::max(inputWaveX(view, wave, 0), r.x + r.w);
        dl.fill({r.x, r.y, end - r.x, r.h}, p.bg);
        dl.fill({r.x, r.y, end - r.x, r.h}, withAlpha(p.danger, 0.35f));
        dl.fill({r.x, r.y, done - r.x, r.h}, p.danger);
    }
    else
    {
        dl.fill(r, now ? p.danger : p.bg);
        insideStroke(dl, r, p.danger, static_cast<float>(tk::borderHairline));
    }
    float x = r.x;
    if (needsShift(v, bars))
    {
        const RectF key{r.x + 6, r.y + 5, kShiftW, r.h - 10};
        controlFrame(dl, key, p.danger, static_cast<float>(tk::borderHairline));
        dl.text(key.x + key.w * 0.5f, middle, Align::Centre, TextStyleId::Label, p.danger, "SHIFT");
        x = key.x + key.w;
    }
    dl.text(x + (r.x + r.w - x) * 0.5f, middle, Align::Centre, TextStyleId::HeadingS, now ? p.bg : p.danger,
            tagText(v, bars));
}

constexpr float kIconX = 15, kIconRoom = 26; // from a pad's right side to an icon's middle, and what each takes

// A press records here
void recordDot(DrawList& dl, float x, float y, std::uint32_t colour)
{
    constexpr float kSize = 11;
    dl.fill({x - kSize / 2, y - kSize / 2, kSize, kSize}, colour, kSize / 2);
}
// REC records here, around the dot when a press does too
void recordRing(DrawList& dl, float x, float y, std::uint32_t colour)
{
    constexpr float kSize = 19;
    dl.stroke({x - kSize / 2, y - kSize / 2, kSize, kSize}, colour, 2, kSize / 2);
}
// A hold deletes here
void bin(DrawList& dl, float x, float y, std::uint32_t colour)
{
    x = std::round(x);
    y = std::round(y);
    dl.fill({x - 2, y - 8, 4, 1}, colour);
    dl.fill({x - 7, y - 6, 14, 1}, colour);
    insideStroke(dl, {x - 5, y - 4, 10, 12}, colour, 1);
    dl.fill({x - 2, y - 1, 1, 6}, colour);
    dl.fill({x + 1, y - 1, 1, 6}, colour);
}

// A pad as it lies on the unit: its number, then its take or what it is doing. The ones a press
// records on have a red frame and a dot: the free ones, and all of them while REC is held. The one REC takes has a
// ring.
void pad(DrawList& dl, const HomeView& view, int i, const UiContext& ctx)
{
    const auto& p = ctx.palette;
    const auto& v = view.capture;
    const auto& c = view.takes.cells[static_cast<std::size_t>(i)];
    const RectF r = rectOf(pastPadBox(i));
    const PadLook look = padLook(c);
    const PadColours k = padColours(look, ctx, 0.35f);
    const bool empty = look == PadLook::Empty, whole = c.state == S::Playing && c.next == S::Empty;
    const bool deleting = whole && i == v.held, records = empty || (whole && v.recHeld);
    if (k.fill != 0)
        controlFill(dl, r, k.fill);
    if (deleting)
        controlFill(dl, {r.x, r.y, std::round(r.w * v.heldShare), r.h}, withAlpha(p.danger, 0.8f));
    controlFrame(dl, r, records ? withAlpha(p.danger, empty ? 0.6f : 1.0f) : k.frame, k.frameWidth);

    const float inset = tk::space[2], middle = r.y + r.h * 0.5f;
    const std::string number = std::to_string(i + 1);
    dl.text(r.x + inset, middle, Align::Left, TextStyleId::Label, deleting ? p.text : k.text, number);
    const float x = r.x + inset + ctx.measure(TextStyleId::Label, "16") + tk::space[2];
    const bool deletes = view.shift && whole && ! records && ! deleting;
    const bool ringed = i == v.recPad && ! deleting;
    float iconX = r.x + r.w - kIconX;
    if (deletes)
    {
        bin(dl, iconX, middle, p.danger);
        iconX -= kIconRoom;
    }
    if (records && ! deleting)
        recordDot(dl, iconX, middle, p.danger);
    if (ringed)
        recordRing(dl, iconX, middle, p.danger);
    const int icons = (deletes ? 1 : 0) + (records || ringed ? 1 : 0);
    const float room = r.x + r.w - (icons > 0 ? static_cast<float>(icons) * kIconRoom : inset) - x;

    std::string text = c.title.empty() ? c.name : c.title;
    std::uint32_t ink = look == PadLook::Armed ? k.text : p.text;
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
        text = i == v.recording && v.beatsTotal > 0 ? doneText(v) : "RECORDING";
    else if (look == PadLook::Armed)
        text = c.reading ? "READING" : "ARMED";
    if (! text.empty())
        dl.text(x, middle, Align::Left, TextStyleId::BodyStrong, ink,
                fittedName(ctx.measure, TextStyleId::BodyStrong, text, room));
    if (i == view.takes.selected && c.state != S::Empty)
        selectedMark(dl, r, p);
}
} // namespace

Box captureTagBox(const HomeView& view, const CaptureView::Bars& bars)
{
    const RectF wave = waveBox(view.capture);
    const float w = bars.mark == Mark::Recording ? kCountW : kTagW + (needsShift(view.capture, bars) ? kShiftW : 0);
    float x = inputWaveX(view, wave, bars.from);
    if (bars.mark == Mark::Chosen) // over a short stretch it ends with it, clear of what comes
        x = std::min(x, inputWaveX(view, wave, bars.to) - w);
    return {std::clamp(x, wave.x, wave.x + wave.w - w), wave.y, w, kTagH};
}

bool otherTagAt(const HomeView& view, int x, int y)
{
    constexpr float kFinger = 44;
    const auto& bars = view.capture.other;
    const Box b = captureTagBox(view, bars);
    return bars.shown() && Box{b.x, b.y, b.w, kFinger}.holds(x, y);
}

void capturePage(DrawList& dl, const HomeView& view, const UiContext& ctx)
{
    wave(dl, view, ctx);
    if (view.capture.window)
        wholeTrack(dl, view, ctx);
    tag(dl, view, view.capture.other, ctx);
    tag(dl, view, view.capture.kept, ctx);
    for (int i = 0; i < 16; ++i)
        pad(dl, view, i, ctx);
}
} // namespace gui::home
