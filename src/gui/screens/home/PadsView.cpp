#include "gui/screens/home/PadsView.h"

#include "gui/screens/home/HomeLayout.h"
#include "gui/screens/home/LaneDraw.h"
#include "gui/screens/home/PadDraw.h"
#include "gui/screens/home/TakeShares.h"
#include "gui/screens/home/WaveDraw.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <string_view>

namespace gui::home
{
namespace
{
namespace tk = ::gui::tokens;

// What a pad waits for or does now, in words. Empty when there is nothing to say.
std::string stateText(const TakeCell& c, PadLook look)
{
    const bool again = c.state == TakeCell::State::Playing && c.next != TakeCell::State::Empty; // a new take of it
    const int beats = again ? c.nextBeats : c.beats;
    char text[32];
    switch (look)
    {
    case PadLook::Armed:
        if (again ? c.nextWaiting : c.waiting)
            return "WAITS FOR BEATS";
        std::snprintf(text, sizeof text, "REC IN %.1f", static_cast<double>(again ? c.nextWaitBeats : c.waitBeats));
        return text;
    case PadLook::Recording:
        std::snprintf(text, sizeof text, "REC %.1f/%d",
                      static_cast<double>(std::clamp(again ? c.nextProgress : c.progress, 0.0f, 1.0f) *
                                          static_cast<float>(beats)),
                      beats);
        return text;
    case PadLook::Starting:
        std::snprintf(text, sizeof text, "IN %.1f", static_cast<double>(std::max(c.launchBeats, 0.0f)));
        return text;
    case PadLook::Stopping:
        return "STOPS";
    case PadLook::Stacked:
        return c.onMain ? "DROPS OUT" : "DROPS IN";
    default:
        return {};
    }
}

// The whole take, its part that plays brighter than the rest, in one colour
void padWave(DrawList& dl, const TakeCell& cell, const RectF& r, std::uint32_t ink)
{
    const float share = roundShare(cell);
    dl.wave(r.x, r.y + r.h * 0.5f, r.h * 0.5f, WaveSide::Both);
    for (int i = 0; static_cast<float>(i) < r.w; ++i)
    {
        const float at = static_cast<float>(i) / std::max(r.w, 1.0f);
        const float into = wrapShare(at - cell.roundStart);
        const bool plays = into < share;
        const float from = plays ? playedShare(cell, into / share) : at;
        solidColumn(dl, takePart<base::WaveLevel>(cell.overview, from, from + 1 / std::max(r.w, 1.0f)), ink,
                    plays ? 0.6f : 0.22f);
    }
}

// One pad: its number, its name and its length on the top line, its waveform under them, and a fill that grows as the
// take goes round or records
void bigPad(DrawList& dl, const TakesView& takes, const UiContext& ctx, int pad)
{
    using S = TakeCell::State;
    const auto& p = ctx.palette;
    const auto& c = takes.cells[static_cast<std::size_t>(pad)];
    const RectF r = rectOf(bigPadBox(kBigPadsBox, pad));
    const PadLook look = padLook(c);
    const PadColours k = padColours(look, ctx, 0.2f);
    constexpr float kPad = 8, kTopY = 13, kWaveY = 25, kWaveBottom = 5, kNameX = 32, kInside = 2;
    if (k.fill != 0)
        controlFill(dl, r, k.fill);
    const bool again = c.state == S::Playing && c.next != S::Empty; // a new take of it records
    const bool records = look == PadLook::Recording;
    if (records || (c.state == S::Playing && c.onMain && showsPlace(c)))
        dl.fill({r.x + kInside, r.y + kInside,
                 (r.w - 2 * kInside) * std::clamp(records && again ? c.nextProgress : c.progress, 0.0f, 1.0f),
                 r.h - 2 * kInside},
                withAlpha(records ? p.danger : p.on, 0.3f), kControlRadius - kInside);
    controlFrame(dl, r, k.frame, k.frameWidth);
    if (c.state == S::Playing)
    {
        const RectF band{r.x + kPad, r.y + kWaveY, r.w - 2 * kPad, r.h - kWaveY - kWaveBottom};
        padWave(dl, c, band, c.onMain ? p.on : p.text);
        if (! c.onMain && showsPlace(c)) // heard in the headphones, or not at all
            dl.fill({r.x + kPad + (r.w - 2 * kPad) * std::clamp(c.progress, 0.0f, 1.0f), band.y, 1, band.h},
                    withAlpha(p.text, 0.5f));
        if (c.onMain && c.heardBars > 0)
            waveTag(dl, ctx, {band.x, band.y + band.h - 11, band.w, 11}, Align::Right,
                    std::to_string(c.heardBars) + (c.heardBars == 1 ? " BAR" : " BARS"), c.stale ? p.warn : p.muted);
    }
    if (pad == takes.selected && c.state != S::Empty)
        controlMark(dl, r, p.text, 3);
    if (pad == takes.browseTake)
        browseMark(dl, r, p);

    const float top = r.y + kTopY;
    const std::string number = std::to_string(pad + 1);
    dl.text(r.x + kPad, top, Align::Left, TextStyleId::Label, c.state == S::Empty ? p.muted : k.text, number);
    if (c.state == S::Empty)
    {
        if (! c.notice.empty()) // why a take could not be made, for a moment
            dl.text(r.x + kPad, r.y + r.h * 0.6f, Align::Left, TextStyleId::Label, p.warn,
                    fitted(ctx.measure, TextStyleId::Label, c.notice, r.w - 2 * kPad));
        return;
    }
    // At the right, its length. What it waits for goes under it, over the waveform.
    float right = r.x + r.w - kPad;
    if (c.beats > 0)
    {
        const std::string length = beatsText(static_cast<float>(c.beats));
        dl.text(right, top, Align::Right, TextStyleId::Label, k.text, length);
        right -= ctx.measure(TextStyleId::Label, length) + tk::space[1];
        const char* scale = c.tempoScale > 1.5f ? "x2" : c.tempoScale < 0.75f ? "/2" : "";
        if (*scale != 0 && c.state == S::Playing)
        {
            dl.text(right, top, Align::Right, TextStyleId::Caption, k.text, scale);
            right -= ctx.measure(TextStyleId::Caption, scale) + tk::space[1];
        }
    }
    const std::string state = stateText(c, look);
    if (! state.empty() || c.tempoOff)
    {
        const std::uint32_t colour = look == PadLook::Armed || records ? p.danger : p.warn;
        const std::string shown = state.empty() ? std::string("TEMPO") : state;
        const float w = ctx.measure(TextStyleId::BodyStrong, shown) + 2 * tk::space[2];
        const RectF tag{r.x + kPad, r.y + kWaveY + 7, std::min(w, r.w - 2 * kPad), 20};
        dl.fill(tag, withAlpha(p.bg, 0.75f));
        dl.text(tag.x + tk::space[2], tag.y + tag.h * 0.5f, Align::Left, TextStyleId::BodyStrong,
                records ? p.text : colour, shown);
    }
    const float mark = sliceMark(dl, c, r.x + kNameX, top, k.text);
    const float nameX = r.x + kNameX + mark;
    padName(dl, ctx, c.name, nameX, top, right - tk::space[1] - nameX, pad == takes.selected, p.text, false);
}

// Over the snapshots: which are on the step keys, which pages hold some, and what the DJ has to know now
void snapshotLine(DrawList& dl, const HomeView& view, const UiContext& ctx)
{
    const auto& p = ctx.palette;
    const auto& s = view.snapshots;
    const float y = kSnapshotLineY;
    dl.text(kScreenLeft, y, Align::Left, TextStyleId::Label, p.muted, "SNAPSHOTS");
    constexpr float kMarkX = 100, kMarkW = 58, kMarkH = 18;
    float right = kMarkX;
    for (int i = 0; i < SnapshotsView::kPages; ++i)
    {
        const RectF r{kMarkX + static_cast<float>(i) * (kMarkW + 4), y - kMarkH * 0.5f, kMarkW, kMarkH};
        right = r.x + r.w;
        const bool shown = i == s.page, armed = s.armed >= 0 && s.armed / SnapshotsView::kKeys == i;
        if (shown)
            dl.fill(r, p.text);
        dl.stroke(r,
                  armed                                ? p.warn
                  : s.any[static_cast<std::size_t>(i)] ? p.muted
                                                       : p.line,
                  static_cast<float>(armed ? tk::borderFocus : tk::borderHairline));
        const int first = i * SnapshotsView::kKeys + 1;
        dl.text(r.x + r.w * 0.5f, y, Align::Centre, TextStyleId::Caption,
                shown                                ? p.bg
                : s.any[static_cast<std::size_t>(i)] ? p.text
                                                     : p.muted,
                std::to_string(first) + "-" + std::to_string(first + SnapshotsView::kKeys - 1));
    }
    right += tk::space[4];
    std::string text;
    std::uint32_t colour = p.warn;
    if (view.browseDeck != 0) // no deck has a tile here
    {
        text = "PUSH FOR DECK " + std::to_string(view.browseDeck);
        colour = p.text;
    }
    else if (! view.note.empty())
        text = view.note;
    else if (s.armed >= 0)
    {
        text = "SNAPSHOT " + std::to_string(s.armed + 1);
        if (s.drops)
            text += " DROPS IN";
        else if (s.waitBeats < 0)
            text += " ARMED";
        else
        {
            const int beats = std::max(static_cast<int>(std::ceil(s.waitBeats)), 1);
            text += " IN " + std::to_string(beats) + (beats == 1 ? " BEAT" : " BEATS");
        }
    }
    if (! text.empty())
        dl.text(kScreenRight, y, Align::Right, TextStyleId::Label, colour,
                fitted(ctx.measure, TextStyleId::Label, text, kScreenRight - right));
}

// A snapshot as its step key: its number, and its 16 pads as they would change what MAIN plays
void snapshotKey(DrawList& dl, const SnapshotsView& s, const UiContext& ctx, int key)
{
    const auto& p = ctx.palette;
    const auto& c = s.cells[static_cast<std::size_t>(key)];
    const RectF r = rectOf(snapshotBox(key));
    const int index = s.page * SnapshotsView::kKeys + key;
    const bool armed = index == s.armed, current = index == s.current;
    const bool lit = ! armed || ::gui::theme::blinkOn(ctx.nowMs, tk::motionBlinkFastMs);
    if (c.stored)
        controlFill(dl, r, p.surface);
    controlFrame(dl, r,
                 armed && lit ? p.warn
                 : current    ? p.text
                 : c.stored   ? p.muted
                              : p.line,
                 static_cast<float>(armed || current ? tk::borderFocus : tk::borderHairline));
    dl.text(r.x + r.w * 0.5f, r.y + 9, Align::Centre, TextStyleId::Caption, c.stored ? p.text : p.muted,
            std::to_string(index + 1));
    if (! c.stored)
        return;
    constexpr float kDot = 7, kPitch = 9;
    const float x0 = r.x + std::floor((r.w - 3 * kPitch - kDot) * 0.5f), y0 = r.y + 16;
    for (int pad = 0; pad < 16; ++pad)
    {
        const auto bit = 1u << pad;
        const int column = pad % 4, row = 3 - pad / 4; // pad 1 bottom left
        const std::uint32_t colour = (c.stays & bit) != 0     ? p.on
                                     : (c.comesIn & bit) != 0 ? p.text
                                     : (c.goesOut & bit) != 0 ? withAlpha(p.danger, 0.6f)
                                                              : p.line;
        dl.fill({x0 + static_cast<float>(column) * kPitch, y0 + static_cast<float>(row) * kPitch, kDot, kDot}, colour);
    }
}
} // namespace

void padsView(DrawList& dl, const HomeView& view, const UiContext& ctx)
{
    for (int i = 0; i < 16; ++i)
        bigPad(dl, view.takes, ctx, i);
    snapshotLine(dl, view, ctx);
    for (int i = 0; i < SnapshotsView::kKeys; ++i)
        snapshotKey(dl, view.snapshots, ctx, i);
}
} // namespace gui::home
