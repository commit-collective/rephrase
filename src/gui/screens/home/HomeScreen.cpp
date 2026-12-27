#include "gui/screens/home/HomeScreen.h"

#include "gui/core/FitText.h"
#include "gui/screens/home/ArrangerLanes.h"
#include "gui/screens/home/FxChainView.h"
#include "gui/screens/home/GrooveView.h"
#include "gui/screens/home/HomeLayout.h"
#include "gui/screens/home/LoopView.h"
#include "gui/screens/home/PadDraw.h"
#include "gui/screens/home/SliceViewer.h"
#include "gui/screens/home/StemsView.h"
#include "gui/screens/home/TakeShares.h"
#include "gui/screens/home/WaveDraw.h"
#include "gui/screens/home/WaveInk.h"
#include "gui/screens/status/StatusHeader.h"

#include "gui/theme/Theme.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <utility>
#include <vector>

namespace gui::home
{
namespace
{
namespace tk = ::gui::tokens;

// The layout on the 800 x 480 lpx canvas, one lpx a pixel of the screen. Edges sit on whole pixels.
constexpr float kLeft = kScreenLeft, kRight = kScreenRight;
constexpr float kLabelY = 12, kValueY = 34; // the header: a label over each value
constexpr float kFooterRuleY = kEncoderTop, kEncNameY = 432, kEncValueY = 459;

// The decks, 1 to 4, then Rephrase's own tile.
constexpr float kTileTop = kTilesTop, kTileH = kTilesHeight, kTilePad = 8;
constexpr float kTileW = kTilesWidth;
float tileX(int i)
{
    return tileBox(i).x;
}

// What the three layouts share. The input's meter is a slim column at the left edge, L and R side by side. In A and
// B the content sits between it and the miniature pads, with the transport above the pads.
constexpr float kCaptionY = kMiniTop - 12;
constexpr float kSideW = kMeterW / 2;
constexpr float kContentLeft = kLanesBox.x, kContentRight = 528;
constexpr float kBelowTiles = kTilesTop + kTilesHeight + 6; // the first free line under the deck tiles
constexpr float kLanesTop = 60;                             // B has no tiles

// The takes: the pads as they lie, pad 1 at the bottom left.

// The meter's range, and where amber and red start.
constexpr float kFloorDb = -60, kWarnDb = -6, kClipDb = -1;

struct Column
{
    float top, bottom;
};

float yOf(const Column& m, float db)
{
    const float t = std::clamp((db - kFloorDb) / -kFloorDb, 0.0f, 1.0f);
    return m.bottom - t * (m.bottom - m.top);
}

std::uint32_t zoneColour(const tk::Palette& p, float db)
{
    return db >= kClipDb ? p.danger : db >= kWarnDb ? p.warn : p.text;
}

// One side's column of the meter, from the bottom: white up to -6 dB, amber up to -1 dB, red above, and its peak.
void side(DrawList& dl, const tk::Palette& p, const Column& m, float x, const Level& level)
{
    if (level.db > kFloorDb)
    {
        const float y = yOf(m, level.db), yWarn = yOf(m, kWarnDb), yClip = yOf(m, kClipDb);
        const float white = std::max(y, yWarn);
        dl.fill({x, white, kSideW, m.bottom - white}, p.text);
        if (y < yWarn)
        {
            const float amber = std::max(y, yClip);
            dl.fill({x, amber, kSideW, yWarn - amber}, p.warn);
        }
        if (y < yClip)
            dl.fill({x, y, kSideW, yClip - y}, p.danger);
    }
    if (level.peakDb > kFloorDb)
    {
        const float y = std::max(yOf(m, level.peakDb), m.top);
        dl.fill({x, y, kSideW, static_cast<float>(tk::borderFocus)}, zoneColour(p, level.peakDb));
    }
}

// LINE IN's meter: a slim column at the left edge, L and R side by side and flush inside it. Its scale is the
// position: the top is 0 dBFS, the bottom -60.
// IN and OUT, side by side. IN is lit in the headphones' cyan while LINE IN is monitored, and amber when LINE IN
// could not be opened.
void meters(DrawList& dl, const HomeView& view, const tk::Palette& p)
{
    for (int which = 0; which < 2; ++which)
    {
        const Box b = meterBox(shownLayout(view), which);
        const bool in = which == 0;
        const Column m{b.y + kMeterLabelH, b.y + b.h};
        const std::uint32_t back = in && ! view.lineIn       ? withAlpha(p.warn, 0.4f)
                                   : in && view.inputMonitor ? withAlpha(p.cue, 0.45f)
                                                             : p.unlit;
        // IN starts over its meter and OUT ends past its own, so the two words fit side by side
        dl.text(in ? b.x - 3 : b.x + b.w + 10, b.y + kMeterLabelH / 2 - 1, in ? Align::Left : Align::Right,
                TextStyleId::Label, in && view.inputMonitor ? p.cue : p.text, in ? "IN" : "OUT");
        dl.fill({b.x, m.top, b.w, m.bottom - m.top}, back);
        const auto& level = in ? view.lineInLevel : view.mainLevel;
        side(dl, p, m, b.x, level[0]);
        side(dl, p, m, b.x + kSideW, level[1]);
    }
}

// A tile's frame. The input deck is framed in red, as REC.
void tileFrame(DrawList& dl, const tk::Palette& p, float x, bool input)
{
    const RectF r{x, kTileTop, kTileW, kTileH};
    if (input)
    {
        dl.fill(r, p.surface);
        insideStroke(dl, r, p.danger, static_cast<float>(tk::borderFocus));
    }
    else
        dl.stroke(r, p.line, static_cast<float>(tk::borderHairline));
}

// A deck: its number (orange while it is the tempo master), its tempo, M for the master or SYNC, and the beat in the
// bar as four thin segments along the bottom, lit while it plays: red on the first beat, then white, or green while
// it is on air. A red frame marks the
// deck the input follows, in any INPUT mode.
void deckTile(DrawList& dl, const UiContext& ctx, float x, int number, const LinkView::Deck& d, bool input)
{
    const auto& p = ctx.palette;
    tileFrame(dl, p, x, input);
    const float mid = kTileTop + 17, right = x + kTileW - kTilePad, valueX = x + kTilePad + 22;
    char text[24];
    std::snprintf(text, sizeof text, "%d", number);
    dl.text(x + kTilePad, mid, Align::Left, TextStyleId::Heading,
            ! d.present ? p.muted
            : d.master  ? p.master
                        : p.text,
            text);
    if (! d.present)
    {
        dl.text(valueX, mid, Align::Left, TextStyleId::Label, p.muted, "NO DECK");
        return;
    }
    if (d.master)
        dl.text(right, mid, Align::Right, TextStyleId::Heading, p.master, "M");
    else if (d.sync)
        dl.text(right, mid, Align::Right, TextStyleId::Caption, p.sync, "SYNC");
    if (d.hasStatus && d.tempo > 0)
    {
        std::snprintf(text, sizeof text, "%.1f", d.tempo);
        dl.text(valueX, mid, Align::Left, TextStyleId::Value, p.text, text);
    }
    else
        dl.text(valueX, mid, Align::Left, TextStyleId::Value, p.muted, "--.-");
    constexpr float kGap = 3, kH = 3;
    const float w = (kTileW - 2 * kTilePad - 3 * kGap) / 4, y = kTileTop + kTileH - 7;
    for (int b = 1; b <= 4; ++b)
    {
        const bool lit = d.playing && d.barBeat == b;
        const std::uint32_t colour = ! lit ? p.unlit : b == 1 ? p.danger : d.onAir ? p.on : p.text;
        dl.fill({x + kTilePad + static_cast<float>(b - 1) * (w + kGap), y, w, kH}, colour);
    }
}

// The layout selector at the right of Rephrase's own tile: A, B, C, D, the one in use filled.
void layoutSelector(DrawList& dl, const HomeView& view, const UiContext& ctx)
{
    const auto& p = ctx.palette;
    for (int i = 0; i < kLayouts; ++i)
    {
        const Box b = layoutBox(i);
        const RectF box{b.x, b.y, b.w, b.h};
        const bool on = view.takePage == TakePage::None && static_cast<int>(view.layout) == i;
        if (on)
            controlFill(dl, box, p.accent);
        else
            controlFrame(dl, box, p.line, static_cast<float>(tk::borderHairline));
        dl.text(box.x + box.w * 0.5f, box.y + box.h * 0.5f, Align::Centre, TextStyleId::Caption,
                on ? p.onAccent : p.muted, kLayoutNames[i]);
    }
}

// Rephrase's own tile: its number on the link and SYNC, which it always is, or why it has no number. Then the layout
// selector.
void ownTile(DrawList& dl, const HomeView& view, const UiContext& ctx, float x)
{
    const auto& p = ctx.palette;
    tileFrame(dl, p, x, false);
    using Phase = LinkView::Phase;
    const auto& link = view.link;
    const float mid = kTileTop + kTileH * 0.5f;
    if (link.phase == Phase::On)
    {
        char text[16];
        std::snprintf(text, sizeof text, "%d", link.number);
        dl.text(x + kTilePad, mid - 8, Align::Left, TextStyleId::Heading, p.text, text);
        dl.text(x + kTilePad, mid + 11, Align::Left, TextStyleId::Caption, p.sync, "SYNC");
    }
    else
    {
        using Words = std::pair<const char*, const char*>; // over one another, the selector has the rest
        const Words why = link.phase == Phase::Off          ? Words{"LINK", "OFF"}
                          : link.phase == Phase::NoNetwork  ? Words{"NO", "LINK"}
                          : link.phase == Phase::NoCable    ? Words{"NO", "CABLE"}
                          : link.phase == Phase::Addressing ? Words{"LINK", "WAITS"}
                          : link.phase == Phase::Listening  ? Words{"LINK", "WAITS"}
                                                            : Words{"NO", "NUM."};
        const bool warn =
            link.phase == Phase::NoNetwork || link.phase == Phase::NoNumber || link.phase == Phase::NoCable;
        dl.text(x + kTilePad, mid - 7, Align::Left, TextStyleId::Caption, warn ? p.warn : p.muted, why.first);
        dl.text(x + kTilePad, mid + 8, Align::Left, TextStyleId::Caption, warn ? p.warn : p.muted, why.second);
    }
    layoutSelector(dl, view, ctx);
}

// The browse knob's cursor: white corners flush with the box's own corners, apart from the selected take's frame
void browseMark(DrawList& dl, const RectF& r, const tk::Palette& p)
{
    constexpr float kLen = 9, kW = 2;
    const float x0 = r.x, y0 = r.y, x1 = r.x + r.w, y1 = r.y + r.h;
    for (const float x : {x0, x1 - kLen})
    {
        dl.fill({x, y0, kLen, kW}, p.text);
        dl.fill({x, y1 - kW, kLen, kW}, p.text);
    }
    for (const float y : {y0, y1 - kLen})
    {
        dl.fill({x0, y, kW, kLen}, p.text);
        dl.fill({x1 - kW, y, kW, kLen}, p.text);
    }
}

void decks(DrawList& dl, const HomeView& view, const UiContext& ctx)
{
    const auto& link = view.link;
    for (int n = 1; n <= 4; ++n)
        deckTile(dl, ctx, tileX(n - 1), n, link.decks[static_cast<std::size_t>(n - 1)],
                 link.followed == n && link.internal == 0);
    ownTile(dl, view, ctx, tileX(4));
    if (view.browseDeck >= 1 && view.browseDeck <= 4)
        browseMark(dl, {tileX(view.browseDeck - 1), kTileTop, kTileW, kTileH}, ctx.palette);
}

// A text's width with each digit as wide as a 0: centred on it, a word stays still while its number turns
float steadyWidth(const UiContext& ctx, TextStyleId style, std::string text)
{
    std::replace_if(text.begin(), text.end(), [](char c) { return c >= '1' && c <= '9'; }, '0');
    return ctx.measure(style, text);
}

// The encoder strip: each knob's name and value centred over it, when it does something on the page. Each keeps to
// its knob's share of the strip, and inside the screen.
void encoders(DrawList& dl, const HomeView& view, const UiContext& ctx)
{
    const auto& p = ctx.palette;
    for (int k = 1; k <= 6; ++k)
    {
        const auto& e = view.encoders[static_cast<std::size_t>(k - 1)];
        if (e.name.empty())
            continue;
        const float x = knobX(k), edge = std::min(x, static_cast<float>(tk::canvasWidth) - x) - 4;
        const float width = std::min(kKnobPitch - tk::space[3], 2 * edge);
        dl.text(x, kEncNameY, Align::Centre, TextStyleId::Label, p.muted,
                fitted(ctx.measure, TextStyleId::Label, e.name, width));
        const std::string value = fitted(ctx.measure, TextStyleId::Heading, e.value, width);
        dl.text(x - steadyWidth(ctx, TextStyleId::Heading, value) / 2, kEncValueY, Align::Left, TextStyleId::Heading,
                e.held       ? withAlpha(p.accent, 0.45f)
                : e.internal ? p.accent
                : e.dim      ? p.muted
                             : p.text,
                value);
    }
}

// What the armed or recording take does, over the pads. Else what a pad does.
void takeLine(DrawList& dl, const TakesView& t, const tk::Palette& p)
{
    using S = TakeCell::State;
    char text[64];
    if (t.focus < 0)
    {
        std::string line(t.hint);
        if (t.firstStep > 1) // not the first page of them
            line = "STEPS " + std::to_string(t.firstStep) + " TO " + std::to_string(t.lastStep) + " \xC2\xB7 " + line;
        dl.text(kRight, kCaptionY, Align::Right, TextStyleId::Caption, p.muted, line);
        return;
    }
    const auto& f = t.cells[static_cast<std::size_t>(t.focus)];
    TakeCell c = f; // a new take of a playing pad: as it records
    if (f.state == S::Playing)
    {
        c.state = f.next;
        c.waiting = f.nextWaiting;
        c.waitBeats = f.nextWaitBeats;
        c.progress = f.nextProgress;
        c.beats = f.nextBeats;
    }
    if (c.state == S::Armed && t.cells[static_cast<std::size_t>(t.focus)].reading)
        std::snprintf(text, sizeof text, "%d \xC2\xB7 READING THE TRACK", t.focus + 1);
    else if (c.state == S::Armed && c.waiting)
        std::snprintf(text, sizeof text, "%d \xC2\xB7 WAITING FOR BEATS", t.focus + 1);
    else if (c.state == S::Armed)
        std::snprintf(text, sizeof text, "%d \xC2\xB7 IN %.1f BEATS", t.focus + 1, static_cast<double>(c.waitBeats));
    else
        std::snprintf(text, sizeof text, "%d \xC2\xB7 REC %.1f / %d", t.focus + 1,
                      static_cast<double>(c.progress * static_cast<float>(c.beats)), c.beats);
    dl.text(kRight, kCaptionY, Align::Right, TextStyleId::Caption, p.text, text);
}

// A pad's progress, inside the selection frame so that the frame never covers it.
void progressStrip(DrawList& dl, const RectF& r, float progress, float height, std::uint32_t colour)
{
    constexpr float kInset = 5; // the selection frame's 3 px and a dark gap
    dl.fill({r.x + kInset, r.y + r.h - kInset - height, (r.w - 2 * kInset) * std::clamp(progress, 0.0f, 1.0f), height},
            colour);
}

// A take on SLICE: three short bars after its number. Gives the width it takes.
float sliceMark(DrawList& dl, const TakeCell& c, float x, float middle, std::uint32_t colour)
{
    if (c.state != TakeCell::State::Playing || ! c.sliced)
        return 0;
    for (int i = 0; i < 3; ++i)
        dl.fill({std::round(x) + static_cast<float>(4 * i), std::round(middle) - 4, 2, 8}, colour);
    return 10;
}

// One pad's take: its number and its length in the top corners, its name under them, and its look (PadLook), with
// a bar at the bottom: how far it recorded, or how far it is through its loop as it plays. A take off the deck's
// tempo says it in place of its name.
void cell(DrawList& dl, const TakeCell& c, int pad, const Box& b, const UiContext& ctx)
{
    using S = TakeCell::State;
    const auto& p = ctx.palette;
    const RectF r{b.x, b.y, b.w, b.h};
    const PadLook look = padLook(c);
    const PadColours k = padColours(look, ctx, 0.85f);
    if (k.fill != 0)
        controlFill(dl, r, k.fill);
    controlFrame(dl, r, k.frame, k.frameWidth);
    const bool again = c.state == S::Playing && c.next != S::Empty;
    if (look == PadLook::Recording)
        progressStrip(dl, r, again ? c.nextProgress : c.progress, 4, p.text);
    else if (c.state == S::Playing && showsPlace(c))
        progressStrip(dl, r, c.progress, 3, p.text);
    const float pad2 = tk::space[2], top = r.y + 12;
    char text[16];
    std::snprintf(text, sizeof text, "%d", pad);
    dl.text(r.x + pad2, top, Align::Left, TextStyleId::Label, k.text, text);
    sliceMark(dl, c, r.x + pad2 + ctx.measure(TextStyleId::Label, text) + tk::space[1], top, k.text);
    if (c.state == S::Empty)
    {
        if (! c.notice.empty()) // why a take could not be made, for a moment
            dl.text(r.x + r.w * 0.5f, r.y + r.h * 0.6f, Align::Centre, TextStyleId::Caption, p.warn,
                    fitted(ctx.measure, TextStyleId::Caption, c.notice, r.w - 2 * pad2));
        return;
    }
    if (c.beats > 0)
    {
        std::snprintf(text, sizeof text, "%d", c.beats);
        dl.text(r.x + r.w - pad2, top, Align::Right, TextStyleId::Label, k.text, text);
    }
    const float nameY = r.y + r.h - 16;
    if (c.tempoOff)
        dl.text(r.x + pad2, nameY, Align::Left, TextStyleId::Caption, p.warn, "TEMPO");
    else if (c.onMain && c.stale) // MAIN has heard it for long
    {
        std::snprintf(text, sizeof text, "%d BARS", c.heardBars);
        dl.text(r.x + pad2, nameY, Align::Left, TextStyleId::Caption, p.warn, text);
    }
    else if (! c.name.empty())
        dl.text(r.x + pad2, nameY, Align::Left, TextStyleId::Caption, k.text,
                fittedName(ctx.measure, TextStyleId::Caption, c.name, r.w - 2 * pad2));
}

void takes(DrawList& dl, const TakesView& t, const UiContext& ctx)
{
    takeLine(dl, t, ctx.palette);
    for (int i = 0; i < 16; ++i)
    {
        const Box b = miniPadBox(i);
        cell(dl, t.cells[static_cast<std::size_t>(i)], i + 1, b, ctx);
        if (i == t.selected && t.cells[static_cast<std::size_t>(i)].state != TakeCell::State::Empty)
            controlMark(dl, {b.x, b.y, b.w, b.h}, ctx.palette.text, 3);
        if (i == t.browseTake)
            browseMark(dl, {b.x, b.y, b.w, b.h}, ctx.palette);
    }
}
// The input deck and its track, as the drive it is on names it, or the input inside Rephrase, centred on `y`. The
// note for the DJ at the right.
void titleRow(DrawList& dl, const HomeView& view, const UiContext& ctx, float y, float right = kRight)
{
    using T = LinkView::Title;
    const auto& p = ctx.palette;
    const auto& link = view.link;
    if (! view.note.empty())
    {
        dl.text(right, y, Align::Right, TextStyleId::Caption, p.warn, view.note);
        right -= ctx.measure(TextStyleId::Caption, view.note) + tk::space[5];
    }
    if (link.internal != 0) // cut from Rephrase itself: no deck, no track
    {
        dl.text(kLeft, y, Align::Left, TextStyleId::Caption, p.accent, inputText(link.internal));
        return;
    }
    char text[64];
    if (link.followed == 0)
        std::snprintf(text, sizeof text,
                      ! link.lineIn                         ? "NO INPUT DECK"
                      : link.clock == LinkView::Clock::Midi ? "LINE IN ON THE MIDI CLOCK"
                                                            : "LINE IN ON THE OWN CLOCK");
    else
        std::snprintf(text, sizeof text, "DECK %d", link.followed);
    dl.text(kLeft, y, Align::Left, TextStyleId::Caption, p.muted, text);
    const float x = kLeft + ctx.measure(TextStyleId::Caption, "DECK 0") + tk::space[4];
    if (link.followed == 0)
        return;
    if (link.titleState == T::Found)
    {
        const std::string title = fitted(ctx.measure, TextStyleId::Label, link.title.empty() ? "UNTITLED" : link.title,
                                         (right - x) * (link.artist.empty() ? 1.0f : 0.65f));
        dl.text(x, y, Align::Left, TextStyleId::Label, p.text, title);
        if (link.artist.empty())
            return;
        const float ax = x + ctx.measure(TextStyleId::Label, title) + tk::space[4];
        dl.text(ax, y, Align::Left, TextStyleId::Label, p.muted,
                fitted(ctx.measure, TextStyleId::Label, link.artist, right - ax));
        return;
    }
    static constexpr const char* kSlots[] = {"", "", "SD", "USB"};
    const char* slot = link.trackSlot >= 2 && link.trackSlot <= 3 ? kSlots[link.trackSlot] : "DRIVE";
    if (link.trackId == 0)
        std::snprintf(text, sizeof text, link.hasTrack ? "A TRACK WITHOUT A REKORDBOX ID" : "NO TRACK");
    else if (link.titleState == T::Reading)
        std::snprintf(text, sizeof text, "READING THE TITLE FROM DECK %d %s", link.trackSource, slot);
    else
        std::snprintf(text, sizeof text, "TRACK %u ON DECK %d %s", static_cast<unsigned>(link.trackId),
                      link.trackSource, slot);
    dl.text(x, y, Align::Left, TextStyleId::Label, p.muted, text);
}

// The time axis across a box: now fixed at the share of the span behind it, the beats evenly spaced. Now is `into` its
// pixel, so a place keeps to whole pixels and steps to the next one when the waveforms do.
struct Axis
{
    float nowX, perBeat, into;
    float at(float beats) const { return nowX + into + beats * perBeat; }
    float x(float beats) const { return std::floor(at(beats) + kSettled); }
    // Off the whole pixels, where many places are: those would flicker between two
    static constexpr float kSettled = 0.02f;
};

Axis axisOf(const TimelineView& t, const RectF& r, float into)
{
    const float span = t.backBeats + t.aheadBeats;
    return {std::round(r.x + r.w * t.backBeats / span), r.w / span, into};
}

// The bars and beats of a deck whose bar is at `phase` now, as Deckbench draws a deck's strip: every other bar a
// little lighter, the downbeats in red and the beats in a dimmer grey, all full height, the past dimmer. `bar` is the
// number of the bar now is in: a shade goes with its bar as it scrolls by. `scale` is one of the deck's beats in the
// master's: its bars at its own tempo.
void beatGrid(DrawList& dl, const tk::Palette& p, const TimelineView& t, const Axis& a, const RectF& r, float phase,
              std::int64_t barNow, float scale = 1)
{
    const float right = r.x + r.w;
    scale = std::clamp(scale, 0.25f, 4.0f);
    const float first = -phase - 4.0f * std::ceil((t.backBeats / scale - phase) / 4.0f);
    for (int n = 0;; ++n)
    {
        const float bar = first + 4.0f * static_cast<float>(n);
        if (bar > t.aheadBeats / scale)
            break;
        const bool lighter = ((barNow + std::lround((bar + phase) / 4.0f)) & 1) != 0;
        const float x0 = std::max(a.x(bar * scale), r.x), x1 = std::min(a.x((bar + 4) * scale), right);
        if (lighter && x1 > x0)
            dl.fill({x0, r.y, x1 - x0, r.h}, withAlpha(p.lineStrong, 0.18f));
        for (int k = 0; k < 4; ++k)
        {
            const float x = a.x((bar + static_cast<float>(k)) * scale);
            if (x < r.x || x > right - 1)
                continue;
            const float dim = bar + static_cast<float>(k) < 0 ? 0.45f : 1.0f;
            if (k == 0)
                dl.fill({x - 1, r.y, 2, r.h}, withAlpha(p.danger, dim));
            else
                dl.fill({x, r.y, 1, r.h}, withAlpha(p.muted, 0.45f * dim));
        }
    }
}

// LINE IN or MAIN, up to now
void pastWave(DrawList& dl, const HomeView& view, const std::array<base::WaveColumn, kTimelinePx>& past,
              std::uint32_t ink, const Axis& a, const RectF& r)
{
    const int shown = std::min(static_cast<int>(a.nowX - r.x), view.timeline.nowPx);
    waveIn(dl, r);
    for (int px = 0; px < shown; ++px)
        waveColumn(dl, past[static_cast<std::size_t>(px)], {view.waveStyle, ink}, 0.85f);
}

// A deck's track, past and ahead, from its analysis: blue without rekordbox's colours, brighter ahead of now where it
// is still to come. `ahead` leaves the past out.
void trackWave(DrawList& dl, const HomeView& view, const tk::Palette& p, const TimelineView::Lane& l, const Axis& a,
               const RectF& r, bool ahead = false)
{
    const auto& t = view.timeline;
    if (! l.hasWave)
        return;
    const float left = ahead ? a.nowX - r.x : 0;
    waveIn(dl, {r.x + left, r.y, r.w - left, r.h});
    for (int px = static_cast<int>(left); px < std::min(static_cast<int>(r.w), t.widthPx); ++px)
        waveColumn(dl, l.wave[static_cast<std::size_t>(px)], {view.waveStyle, p.sync},
                   r.x + static_cast<float>(px) < a.nowX ? 0.5f : 1.0f);
}

// The input deck's lane, when it is on the link.
const TimelineView::Lane* inputLane(const TimelineView& t)
{
    for (int i = 0; i < t.laneCount; ++i)
        if (t.lanes[static_cast<std::size_t>(i)].input)
            return &t.lanes[static_cast<std::size_t>(i)];
    return nullptr;
}

// Whether the input's waveform is LINE IN up to now: while SAMPLING, or when its track has none
bool showsLineIn(const HomeView& view, const TimelineView::Lane* input)
{
    return view.sampling || input == nullptr || ! input->hasWave;
}
// The input: LINE IN with the track only ahead of now, or its track alone
void inputWave(DrawList& dl, const HomeView& view, const tk::Palette& p, const TimelineView::Lane* input, const Axis& a,
               const RectF& r)
{
    const bool lineIn = showsLineIn(view, input);
    if (lineIn)
        pastWave(dl, view, view.timeline.past, p.text, a, r);
    if (input != nullptr)
        trackWave(dl, view, p, *input, a, r, lineIn);
}

RectF rectOf(const Box& b)
{
    return {b.x, b.y, b.w, b.h};
}

// Which sound a waveform is, over its left or right end
void waveTag(DrawList& dl, const UiContext& ctx, const RectF& r, Align side, std::string_view text)
{
    constexpr float kTagH = 11, kPad = 4;
    const float w = ctx.measure(TextStyleId::Caption, text) + 2 * kPad, h = std::min(kTagH, r.h);
    const float x = side == Align::Left ? r.x : r.x + r.w - w;
    dl.fill({x, r.y, w, h}, withAlpha(ctx.palette.bg, 0.7f));
    dl.text(x + kPad, r.y + h * 0.5f, Align::Left, TextStyleId::Caption, ctx.palette.text, text);
}

// A and C's waveforms in `s`, each with its name. INPUT inside Rephrase has no waveform but MAIN's.
void signalWaves(DrawList& dl, const HomeView& view, const UiContext& ctx, const Axis& a, const SignalBoxes& s)
{
    const auto& p = ctx.palette;
    const auto& t = view.timeline;
    const RectF top = rectOf(s.input);
    if (view.sampling && view.link.internal != 0)
    {
        pastWave(dl, view, t.output, p.on, a, top);
        waveTag(dl, ctx, top, Align::Left, "MAIN");
        return;
    }
    const auto* input = inputLane(t);
    const std::string deck = input != nullptr && input->hasWave ? inputText(input->number) : std::string{};
    const bool lineIn = showsLineIn(view, input);
    inputWave(dl, view, p, input, a, top);
    waveTag(dl, ctx, top, Align::Left, lineIn ? std::string_view{"LINE IN"} : std::string_view{deck});
    if (lineIn && ! deck.empty())
        waveTag(dl, ctx, top, Align::Right, deck);
    if (view.sampling)
        return;
    pastWave(dl, view, t.output, p.on, a, rectOf(s.main));
    waveTag(dl, ctx, rectOf(s.main), Align::Left, "MAIN");
}

// The ground of a lane of A or C under its waveforms, with the master's bars
void signalGround(DrawList& dl, const HomeView& view, const tk::Palette& p, const Axis& a, const SignalBoxes& s)
{
    const auto& t = view.timeline;
    for (const Box& b : {s.input, s.main})
    {
        if (b.h <= 0)
            continue;
        dl.fill(rectOf(b), p.unlit);
        if (t.beats)
            beatGrid(dl, p, t, a, rectOf(b), t.phase, t.bar);
    }
}

// The take's rounds as it plays them, one after the other from `roundFrom`: each the part of the take its round reads.
// A round starts on a whole pixel, so its columns stay the same as it scrolls. In one colour, as it is small.
void takeWave(DrawList& dl, const TakeCell& cell, const RectF& r, float roundFrom, float pixelsPerRound,
              std::uint32_t ink, float alpha)
{
    const float round = std::max(pixelsPerRound, 1.0f), column = roundShare(cell) / round;
    const auto first = static_cast<int>(std::lround(r.x)), end = static_cast<int>(std::lround(r.x + r.w));
    dl.wave(static_cast<float>(first), r.y + r.h * 0.5f, r.h * 0.5f - 1, WaveSide::Both);
    for (int px = first; px < end; ++px)
    {
        const auto x = static_cast<float>(px);
        const float start = std::round(roundFrom + std::floor((x + 0.5f - roundFrom) / round) * round);
        const float from = playedShare(cell, std::clamp((x - start) / round, 0.0f, 0.9999f));
        solidColumn(dl, takePart<base::WaveLevel>(cell.overview, from, from + column), ink, alpha);
    }
}

// The whole take across `r`, the part its round plays brighter than the rest: half a waveform, hanging from r's top
// edge, in one colour
void wholeWave(DrawList& dl, const TakeCell& cell, const RectF& r, std::uint32_t ink, float bright, float dim)
{
    const float share = roundShare(cell);
    dl.wave(r.x, r.y, r.h, WaveSide::Down);
    for (int i = 0; static_cast<float>(i) < r.w; ++i)
    {
        const float at = static_cast<float>(i) / std::max(r.w, 1.0f);
        const float into = wrapShare(at - cell.roundStart);
        const bool plays = into < share;
        const float from = plays ? playedShare(cell, into / share) : at;
        const auto c = takePart<base::WaveLevel>(cell.overview, from, from + 1 / std::max(r.w, 1.0f));
        solidColumn(dl, c, ink, plays ? bright : dim);
    }
}
// Where the take plays now across the whole take of `r`: it runs through its round and goes back to its start
float playheadX(const TakeCell& cell, const RectF& r)
{
    return r.x + r.w * wrapShare(cell.roundStart + std::clamp(cell.progress, 0.0f, 1.0f) * roundShare(cell));
}

// The takes' clips in `rows`, a row for each take by pad, stretched to fill it: green on air, white
// stopped or while cut. Where a take was cut is also tinted over `cutBand`, the waveform it came from. A row too thin
// for a name keeps its pad's number.
constexpr float kNamedRowH = 13;
void clipRows(DrawList& dl, const HomeView& view, const UiContext& ctx, const Axis& a, const RectF& rows,
              const RectF& cutBand)
{
    const auto& p = ctx.palette;
    const auto& t = view.timeline;
    const Box rowsBox{rows.x, rows.y, rows.w, rows.h};
    using K = TimelineView::Clip::Kind;
    for (int i = 0; i < t.clipCount; ++i)
    {
        const auto& c = t.clips[static_cast<std::size_t>(i)];
        const float x0 = std::max(a.x(c.from), rows.x), x1 = std::min(a.x(c.to), rows.x + rows.w);
        if (x1 - x0 < 1)
            continue;
        const Box row = rowBox(rowsBox, t.rowCount, c.row);
        const float y = row.y, rowH = row.h;
        if (c.pad - 1 == view.takes.selected) // the selected take's clips, outlined
            dl.stroke({x0 - 1, y - 1, x1 - x0 + 2, rowH + 2}, p.accent, static_cast<float>(tk::borderFocus));
        const std::uint32_t colour = c.kind == K::Plays || c.kind == K::Cut ? (c.onMain ? p.on : p.text) : p.text;
        switch (c.kind)
        {
        case K::Cut:
            dl.stroke({x0, y, x1 - x0, rowH}, withAlpha(colour, 0.7f), 1);
            if (cutBand.h > 0)
                dl.fill({x0, cutBand.y, x1 - x0, cutBand.h}, withAlpha(colour, 0.12f));
            break;
        case K::Recording:
            dl.fill({x0, y, x1 - x0, rowH}, p.text);
            break;
        case K::Coming:
            dl.stroke({x0, y, x1 - x0, rowH}, p.text, 1);
            break;
        case K::Plays:
        {
            const float alpha = c.silent ? 0.35f : 1.0f;
            const float round = std::max(c.roundBeats, 0.25f);
            dl.fill({x0, y, x1 - x0, rowH}, withAlpha(colour, 0.22f * alpha));
            takeWave(dl, view.takes.cells[static_cast<std::size_t>(c.pad - 1)], {x0, y, x1 - x0, rowH},
                     a.x(c.roundStart), round * a.perBeat, colour, alpha * 0.8f);
            for (float b = c.roundStart; a.x(b) < x1; b += round) // where each round starts
                if (a.x(b) >= x0)
                    dl.fill({a.x(b), y, 1, rowH}, withAlpha(colour, alpha));
            break;
        }
        }
        // Its pad and, where the row has room, its name
        if (x1 - x0 >= 12)
        {
            const auto& cell = view.takes.cells[static_cast<std::size_t>(c.pad - 1)];
            std::string label = std::to_string(c.pad);
            if (! cell.name.empty() && rowH >= kNamedRowH)
                label += "  " + cell.name;
            const TextStyleId style = rowH >= 20 ? TextStyleId::Label : TextStyleId::Caption;
            dl.text(x0 + 4, y + rowH * 0.5f, Align::Left, style, c.kind == K::Recording ? p.bg : p.text,
                    fittedName(ctx.measure, style, label, x1 - x0 - 8));
        }
    }
}

// A: one big timeline. The waveforms over the master's bars, the takes' rows under them.
void timeline(DrawList& dl, const HomeView& view, const UiContext& ctx, const RectF& r)
{
    const auto& p = ctx.palette;
    const auto& t = view.timeline;
    const Axis a = axisOf(t, r, t.intoPx);
    // The waveforms' lane at the top, then the takes' rows: the same bars and now
    const RectF rows = rectOf(timelineRowsBox(view.sampling));
    const SignalBoxes signals = signalBoxes({r.x, r.y, r.w, rows.y - kLaneGap - r.y}, view.sampling);
    const RectF wave = rectOf(signals.input);
    signalGround(dl, view, p, a, signals);
    dl.fill(rows, p.unlit);
    if (t.beats)
        beatGrid(dl, p, t, a, rows, t.phase, t.bar);
    // SAMPLING: what SHIFT + an empty pad would take now, shaded under the waveforms
    if (t.retroShown)
    {
        const float x0 = a.x(t.retroFrom), x1 = a.x(t.retroTo);
        dl.fill({x0, wave.y, x1 - x0, wave.h}, withAlpha(p.accent, 0.22f));
        dl.fill({x0, wave.y, 1, wave.h}, withAlpha(p.accent, 0.8f));
        dl.fill({x1 - 1, wave.y, 1, wave.h}, withAlpha(p.accent, 0.8f));
    }
    // Where the input changed deck: a thin line and the deck it went to
    for (int i = 0; i < t.switchCount; ++i)
    {
        const auto& s = t.switches[static_cast<std::size_t>(i)];
        const float x = a.x(s.at);
        dl.fill({x - 1, wave.y, 2, wave.h}, p.warn);
        char deck[4];
        std::snprintf(deck, sizeof deck, "%d", s.deck);
        dl.text(x + 3, wave.y + wave.h * 0.5f, Align::Left, TextStyleId::Caption, p.warn, deck);
    }
    signalWaves(dl, view, ctx, a, signals);
    clipRows(dl, view, ctx, a, rows, wave);
    playhead(dl, a.nowX, r.y, r.y + r.h, p.text);
}

// B: a lane for each deck on the link, its own bars on the master's time, then Rephrase's output in a lane of its own:
// what it plays on MAIN. Each lane shows its deck's track, and the input deck's lane LINE IN up to now while SAMPLING.
// A touch on a deck's lane makes it the input (app/Home).
void lanes(DrawList& dl, const HomeView& view, const UiContext& ctx)
{
    const auto& p = ctx.palette;
    const auto& t = view.timeline;
    const RectF r{kLanesBox.x, kLanesBox.y, kLanesBox.w, kLanesBox.h};
    const Axis a = axisOf(t, r, t.intoPx);
    constexpr float kLabelH = 14;
    const int n = t.laneCount;
    if (n == 0 && view.link.lineIn && view.sampling) // LINE IN takes the decks' place
    {
        const RectF lane = rectOf(laneBox(0, 1));
        dl.fill(lane, p.unlit);
        if (t.beats)
            beatGrid(dl, p, t, a, lane, t.phase, t.bar);
        inputWave(dl, view, p, nullptr, a, lane);
        waveTag(dl, ctx, lane, Align::Left, "LINE IN");
    }
    else if (n == 0)
        dl.text(r.x + r.w * 0.5f, r.y + (r.h - outputLaneHeight()) * 0.5f, Align::Centre, TextStyleId::Label, p.muted,
                "NO DECKS ON THE LINK");
    char text[48];
    bool browsedShown = false;
    for (int i = 0; i < n; ++i)
    {
        const auto& l = t.lanes[static_cast<std::size_t>(i)];
        const auto& d = view.link.decks[static_cast<std::size_t>(l.number - 1)];
        const Box b = laneBox(i, n);
        const RectF lane{b.x, b.y, b.w, b.h};
        dl.fill(lane, p.unlit);
        const RectF body{lane.x, lane.y + kLabelH, lane.w, lane.h - kLabelH};
        if (l.beats)
            beatGrid(dl, p, t, axisOf(t, r, l.intoPx), body, l.phase, l.bar, l.beatScale);
        if (l.input)
        {
            inputWave(dl, view, p, &l, a, body);
            if (showsLineIn(view, &l))
                waveTag(dl, ctx, body, Align::Left, "LINE IN");
            insideStroke(dl, lane, p.danger, static_cast<float>(tk::borderFocus)); // the input deck: red, as REC
        }
        else
            trackWave(dl, view, p, l, a, body);
        if (d.tempo > 0)
            std::snprintf(text, sizeof text, "%d  %s  %.1f", l.number, d.model.data(), d.tempo);
        else
            std::snprintf(text, sizeof text, "%d  %s", l.number, d.model.data());
        dl.text(lane.x + 4, lane.y + kLabelH * 0.5f + 1, Align::Left, TextStyleId::Caption,
                d.playing ? p.text : p.muted, text);
        const float tagRight = lane.x + lane.w - 4;
        if (d.master)
            dl.text(tagRight, lane.y + kLabelH * 0.5f + 1, Align::Right, TextStyleId::Caption, p.master, "MASTER");
        if (d.onAir)
            dl.fill({lane.x + 1, lane.y + lane.h - 2, lane.w - 2, 2}, p.on);
        if (view.browseDeck == l.number)
        {
            browseMark(dl, lane, p);
            browsedShown = true;
        }
    }
    // A deck the cursor is on but not on the link has no lane: say so where the lanes are.
    if (view.browseDeck != 0 && ! browsedShown)
    {
        std::snprintf(text, sizeof text, "DECK %d IS NOT ON THE LINK", view.browseDeck);
        const float w = ctx.measure(TextStyleId::Label, text) + 2 * tk::space[3];
        const RectF tag{r.x + (r.w - w) * 0.5f, r.y + (r.h - outputLaneHeight()) * 0.5f - 12, w, 24};
        dl.fill(tag, p.bg);
        dl.text(tag.x + tag.w * 0.5f, tag.y + tag.h * 0.5f, Align::Centre, TextStyleId::Label, p.text, text);
        browseMark(dl, tag, p);
    }
    // Rephrase's output: what it played on MAIN, up to now
    const Box o = outputLaneBox();
    const RectF out{o.x, o.y, o.w, o.h};
    dl.fill(out, p.unlit);
    const RectF body{out.x, out.y + kLabelH, out.w, out.h - kLabelH};
    if (t.beats)
        beatGrid(dl, p, t, a, body, t.phase, t.bar);
    pastWave(dl, view, t.output, p.on, a, body);
    dl.text(out.x + 4, out.y + kLabelH * 0.5f + 1, Align::Left, TextStyleId::Caption, p.text, "REPHRASE ON MAIN");
    playhead(dl, a.nowX, r.y, r.y + r.h, p.text);
}

// C: a strip of the master's bars over the big pads, with A's waveforms.
void barStrip(DrawList& dl, const HomeView& view, const UiContext& ctx, const RectF& r)
{
    const auto& p = ctx.palette;
    const auto& t = view.timeline;
    const Axis a = axisOf(t, r, t.intoPx);
    const SignalBoxes signals = signalBoxes({r.x, r.y, r.w, r.h}, view.sampling);
    signalGround(dl, view, p, a, signals);
    signalWaves(dl, view, ctx, a, signals);
    playhead(dl, a.nowX, r.y, r.y + r.h, p.text);
}

// C: the pads as they lie, big. Each has its number and its length in the top corners, where they never move, and
// what it waits for between them. Its name runs across the pad over the centre line, half its waveform under it. Green
// on MAIN, red while it records, with a white strip at the bottom for how far it recorded or how far it is through its
// round, and a thick white frame on the selected take.
void bigPads(DrawList& dl, const HomeView& view, const UiContext& ctx, const RectF& r)
{
    using S = TakeCell::State;
    const auto& p = ctx.palette;
    char text[48];
    constexpr float kPad = 8;
    for (int i = 0; i < 16; ++i)
    {
        const auto& c = view.takes.cells[static_cast<std::size_t>(i)];
        const Box b = bigPadBox({r.x, r.y, r.w, r.h}, i);
        const RectF cell{b.x, b.y, b.w, b.h};
        const PadLook look = padLook(c);
        const PadColours k = padColours(look, ctx, 0.35f);
        if (k.fill != 0)
            dl.fill(cell, k.fill);
        dl.stroke(cell, k.frame, k.frameWidth);
        const bool again = c.state == S::Playing && c.next != S::Empty; // a new take of it records
        // The top line, the name over the waveform's centre line, then half the waveform under it
        constexpr float kTopY = 10, kNameY = 25, kLineY = 33, kWaveBottom = 10; // over the progress strip
        if (c.state == S::Playing)
        {
            const RectF band{cell.x + 4, cell.y + kLineY, cell.w - 8, cell.h - kLineY - kWaveBottom};
            dl.fill({band.x, band.y, band.w, 1}, withAlpha(p.text, 0.2f));
            wholeWave(dl, c, band, p.text, 0.45f, 0.18f);
            if (showsPlace(c))
                dl.fill({playheadX(c, band), band.y, 1, band.h}, withAlpha(p.text, 0.4f));
        }
        if (look == PadLook::Recording)
            progressStrip(dl, cell, again ? c.nextProgress : c.progress, 4, p.text);
        else if (c.state == S::Playing && showsPlace(c))
            progressStrip(dl, cell, c.progress, 3, p.text);
        if (i == view.takes.selected && c.state != S::Empty)
            insideStroke(dl, cell, p.text, 3);
        if (i == view.takes.browseTake)
            browseMark(dl, cell, p);

        const float top = cell.y + kTopY, row = cell.y + kNameY;
        std::snprintf(text, sizeof text, "%d", i + 1);
        dl.text(cell.x + kPad, top, Align::Left, TextStyleId::Label, c.state == S::Empty ? p.muted : k.text, text);
        float stateLeft = cell.x + kPad + ctx.measure(TextStyleId::Label, text) + tk::space[3];
        stateLeft += sliceMark(dl, c, stateLeft - tk::space[1], top, k.text);
        if (c.state == S::Empty)
        {
            if (! c.notice.empty()) // why a take could not be made, for a moment
                dl.text(cell.x + kPad, row, Align::Left, TextStyleId::Label, p.warn,
                        fitted(ctx.measure, TextStyleId::Label, c.notice, cell.w - 2 * kPad));
            continue;
        }
        const int beats =
            look == PadLook::Armed || look == PadLook::Recording ? (again ? c.nextBeats : c.beats) : c.beats;
        float stateRight = cell.x + cell.w - kPad; // a state ends where the length begins
        if (beats > 0)
        {
            const std::string length = beatsText(static_cast<float>(beats));
            dl.text(stateRight, top, Align::Right, TextStyleId::Value, k.text, length);
            stateRight -= ctx.measure(TextStyleId::Value, length) + tk::space[1];
            const char* scale = c.tempoScale > 1.5f ? "x2" : c.tempoScale < 0.75f ? "/2" : "";
            if (*scale != 0 && c.state == S::Playing)
            {
                dl.text(stateRight, top, Align::Right, TextStyleId::Caption, k.text, scale);
                stateRight -= ctx.measure(TextStyleId::Caption, scale);
            }
        }
        stateRight -= tk::space[3];
        // Its state in words
        std::string_view state;
        std::uint32_t stateColour = k.text;
        switch (look)
        {
        case PadLook::Armed:
            stateColour = p.danger;
            if (again ? c.nextWaiting : c.waiting)
                state = "WAITS FOR BEATS";
            else
            {
                std::snprintf(text, sizeof text, "REC IN %.1f",
                              static_cast<double>(again ? c.nextWaitBeats : c.waitBeats));
                state = text;
            }
            break;
        case PadLook::Recording:
        {
            const float done = std::clamp(again ? c.nextProgress : c.progress, 0.0f, 1.0f);
            std::snprintf(text, sizeof text, "REC %.1f/%d", static_cast<double>(done * static_cast<float>(beats)),
                          beats);
            state = text;
            break;
        }
        case PadLook::Starting:
            std::snprintf(text, sizeof text, "IN %.1f", static_cast<double>(std::max(c.launchBeats, 0.0f)));
            state = text;
            break;
        case PadLook::Stopping:
            state = "STOPS";
            break;
        case PadLook::Stacked:
            stateColour = p.warn;
            state = c.onMain ? "DROPS OUT" : "DROPS IN";
            break;
        default:
            break;
        }
        // What it waits for or does now, between the number and the length. A state for the moment comes first,
        // TEMPO when it has cleared, else how long MAIN has heard it.
        std::uint32_t restColour = p.warn;
        std::string_view shown = ! state.empty() ? state : c.tempoOff ? std::string_view("TEMPO") : "";
        if (shown.empty() && c.onMain && c.heardBars > 0)
        {
            std::snprintf(text, sizeof text, "%d BAR%s", c.heardBars, c.heardBars == 1 ? "" : "S");
            shown = text;
            restColour = c.stale ? p.warn : p.muted;
        }
        if (! shown.empty() && stateRight > stateLeft)
            dl.text(stateRight, top, Align::Right, TextStyleId::Label, ! state.empty() ? stateColour : restColour,
                    fitted(ctx.measure, TextStyleId::Label, std::string(shown), stateRight - stateLeft));
        // The name across the pad, in one size on every pad
        padName(dl, ctx, c.name, cell.x + kPad, row, cell.w - 2 * kPad, i == view.takes.selected, p.text, false);
    }
}

// The panel over the miniature pads: the selected take by its number, its own tempo and its name, which scrolls when
// too long.
void selectedTake(DrawList& dl, const HomeView& view, const UiContext& ctx, bool countHidden)
{
    const auto& p = ctx.palette;
    const int sel = view.takes.selected;
    const float y = kPanelTop + 6;
    if (countHidden && view.timeline.hiddenTakes > 0) // the takes left out of A's rows, away from them and their touch
    {
        char more[32];
        std::snprintf(more, sizeof more, "%d HIDDEN", view.timeline.hiddenTakes);
        dl.text(kRight, y, Align::Right, TextStyleId::Label, p.muted, more);
    }
    if (sel < 0 || sel >= static_cast<int>(view.takes.cells.size()) ||
        view.takes.cells[static_cast<std::size_t>(sel)].state == TakeCell::State::Empty)
    {
        dl.text(kPanelLeft, y, Align::Left, TextStyleId::Label, p.muted, "NO TAKE SELECTED");
        return;
    }
    const auto& c = view.takes.cells[static_cast<std::size_t>(sel)];
    char text[16];
    std::snprintf(text, sizeof text, "TAKE %d", sel + 1);
    dl.text(kPanelLeft, y, Align::Left, TextStyleId::Label, p.accent, text);
    if (c.bpm > 0)
    {
        const float x = kPanelLeft + ctx.measure(TextStyleId::Label, text) + 2 * tk::space[2];
        std::snprintf(text, sizeof text, "%.1f BPM", static_cast<double>(c.bpm));
        dl.text(x, y, Align::Left, TextStyleId::Label, p.muted, text);
    }
    padName(dl, ctx, c.name.empty() ? std::string("UNNAMED") : c.name, kPanelLeft, y + 24, kRight - kPanelLeft, true,
            c.name.empty() ? p.muted : p.text, true);
}

// The header, each value centred under its label: Rephrase's transport, the master's bar and tempo, the input deck,
// CUE, and the mode. SAMPLING is outlined in red, and filled while a take records.
void header(DrawList& dl, const HomeView& view, const UiContext& ctx)
{
    using State = TransportView::State;
    const auto& p = ctx.palette;
    char text[48];
    const float pad = tk::space[2];
    // The middle of each column
    constexpr float kStateX = 64, kBarX = 169, kMasterX = 282, kInputX = 389, kCueX = 490, kFxX = 591;
    dl.text(kStateX, kLabelY, Align::Centre, TextStyleId::Label, p.muted, "REPHRASE");
    const auto boxed = [&](float x, const char* word, std::uint32_t colour, std::uint32_t fill, bool filled)
    {
        const float w = std::round(ctx.measure(TextStyleId::Heading, word)) + 2 * pad;
        const RectF box{std::round(x - w / 2), kValueY - 13, w, 26};
        if (filled)
            dl.fill(box, fill);
        else
            insideStroke(dl, box, fill, static_cast<float>(tk::borderFocus));
        dl.text(x, kValueY, Align::Centre, TextStyleId::Heading, colour, word);
    };
    const bool flash = ::gui::theme::blinkOn(ctx.nowMs, tk::motionBlinkFastMs);
    if (view.gate.dropping)
        boxed(kStateX, "DROP", flash ? p.bg : p.text, flash ? p.text : p.lineStrong, flash);
    else if (view.gate.on)
        boxed(kStateX, "HOLD", p.bg, p.warn, true);
    else
        switch (view.transport.state)
        {
        case State::Playing:
            dl.text(kStateX, kValueY, Align::Centre, TextStyleId::Heading, p.on, "PLAYING");
            break;
        case State::Stopped:
            boxed(kStateX, "STOPPED", p.text, p.lineStrong, false);
            break;
        case State::Paused:
            boxed(kStateX, "PAUSED", p.bg, p.warn, true);
            break;
        case State::Starting:
            std::snprintf(text, sizeof text, "IN %.1f", static_cast<double>(std::max(view.transport.startBeats, 0.0f)));
            boxed(kStateX, text, p.text, flash ? p.text : p.lineStrong, false);
            break;
        }

    const auto& t = view.timeline;
    dl.text(kBarX, kLabelY, Align::Centre, TextStyleId::Label, p.muted, "BAR");
    if (t.beats)
        std::snprintf(text, sizeof text, "%lld.%d", static_cast<long long>(std::max<std::int64_t>(t.bar + 1, 1)),
                      std::clamp(static_cast<int>(t.phase) + 1, 1, 4));
    else
        std::snprintf(text, sizeof text, "-.-");
    dl.text(kBarX, kValueY, Align::Centre, TextStyleId::ValueL, t.beats ? p.text : p.muted, text);

    const int master = view.link.masterNumber;
    const double tempo = view.link.masterTempo;
    const bool deckLeads = view.link.clock == LinkView::Clock::Master;
    if (! deckLeads)
        std::snprintf(text, sizeof text, view.link.clock == LinkView::Clock::Midi ? "MIDI CLOCK" : "OWN CLOCK");
    else if (master != 0)
        std::snprintf(text, sizeof text, "MASTER %d", master);
    else
        std::snprintf(text, sizeof text, "NO MASTER");
    dl.text(kMasterX, kLabelY, Align::Centre, TextStyleId::Label,
            ! deckLeads   ? p.text
            : master != 0 ? p.master
                          : p.muted,
            text);
    if (tempo > 0)
        std::snprintf(text, sizeof text, "%.1f", tempo);
    else
        std::snprintf(text, sizeof text, "--.-");
    const float tempoW = ctx.measure(TextStyleId::ValueL, text), unitW = ctx.measure(TextStyleId::Caption, "BPM");
    const float tempoX = std::round(kMasterX - (tempoW + tk::space[1] + unitW) / 2);
    dl.text(tempoX, kValueY, Align::Left, TextStyleId::ValueL, tempo > 0 ? p.text : p.muted, text);
    dl.text(tempoX + tempoW + tk::space[1], kValueY + 4, Align::Left, TextStyleId::Caption, p.muted, "BPM");

    dl.text(kInputX, kLabelY, Align::Centre, TextStyleId::Label, p.muted, view.link.direct ? "DIRECT" : "INPUT");
    if (view.link.internal != 0)
        dl.text(kInputX, kValueY, Align::Centre, TextStyleId::Heading, p.accent, inputText(view.link.internal));
    else if (view.link.followed != 0)
    {
        std::snprintf(text, sizeof text, "DECK %d", view.link.followed);
        dl.text(kInputX, kValueY, Align::Centre, TextStyleId::Heading, p.danger, text);
    }
    else if (view.link.lineIn)
        dl.text(kInputX, kValueY, Align::Centre, TextStyleId::Heading, p.danger, "LINE IN");
    else
        dl.text(kInputX, kValueY, Align::Centre, TextStyleId::Heading, p.muted, "NONE");

    // CUE: filled while what plays is heard in the headphones alone, and the beats until it turns on or off
    dl.text(kCueX, kLabelY, Align::Centre, TextStyleId::Label, view.cue == Cue::Off ? p.muted : p.cue, "CUE");
    if (view.cue == Cue::Off)
        dl.text(kCueX, kValueY, Align::Centre, TextStyleId::Heading, p.muted, "OFF");
    else if (view.cue == Cue::On)
        boxed(kCueX, "PHONES", p.bg, p.cue, true);
    else
    {
        std::snprintf(text, sizeof text, "%s %.1f", view.cue == Cue::Waits ? "IN" : "OUT",
                      static_cast<double>(std::max(view.cueBeats, 0.0f)));
        boxed(kCueX, text, p.text, flash ? p.cue : p.lineStrong, false);
    }

    // MAIN's effect, which the strip and FX ON play
    const auto& fx = view.mainFx;
    const auto lit = fx.leaving && flash ? p.warn : fx.on ? p.on : p.muted;
    std::snprintf(text, sizeof text, "FX %d%%", fx.percent);
    dl.text(kFxX, kLabelY, Align::Centre, TextStyleId::Label, lit, text);
    dl.text(kFxX, kValueY, Align::Centre, TextStyleId::Heading, fx.on ? lit : p.text, fx.name);

    // The mode, over Rephrase's own tile
    bool recording = false;
    for (const auto& c : view.takes.cells)
        recording = recording || padLook(c) == PadLook::Recording;
    const Box own = tileBox(4);
    const RectF mode{own.x, 8, kRight - own.x, kHeaderBottom - 14};
    if (! view.sampling)
        dl.stroke(mode, p.lineStrong, static_cast<float>(tk::borderHairline));
    else if (recording)
        dl.fill(mode, p.danger);
    else
        insideStroke(dl, mode, p.danger, static_cast<float>(tk::borderFocus));
    // MAIN's loop shows on every page: with one on, the takes are not what is heard
    const float modeX = mode.x + mode.w * 0.5f, modeY = mode.y + mode.h * 0.5f;
    dl.text(modeX, view.loop.on ? modeY - 8 : modeY, Align::Centre,
            view.loop.on ? TextStyleId::Label : TextStyleId::Heading, p.text, view.sampling ? "SAMPLING" : "PERFORM");
    if (view.loop.on)
        dl.text(modeX, modeY + 9, Align::Centre, TextStyleId::Label, view.loop.waits ? p.warn : p.on,
                "LOOP " + view.loop.name);
}
} // namespace

void HomeScreen::build(DrawList& dl, const HomeView& view, const UiContext& ctx) const
{
    const auto& p = ctx.palette;
    dl.fill({0, 0, static_cast<float>(tk::canvasWidth), static_cast<float>(tk::canvasHeight)}, p.bg);

    header(dl, view, ctx);
    dl.fill({kLeft, kHeaderBottom, kRight - kLeft, static_cast<float>(tk::borderHairline)}, p.line);

    switch (shownLayout(view))
    {
    case Layout::Timeline:
        decks(dl, view, ctx);
        titleRow(dl, view, ctx, kBelowTiles + 5);
        meters(dl, view, p);
        if (view.takePage == TakePage::Fx)
            fxChainView(dl, view, ctx);
        else if (view.takePage == TakePage::Slice || view.takePage == TakePage::Groove)
        {
            sliceViewer(dl, view, ctx, {kSliceBox.x, kSliceBox.y, kSliceBox.w, kSliceBox.h});
            grooveStrip(dl, view, ctx);
        }
        else if (view.takePage == TakePage::Loop)
            loopPage(dl, view, ctx);
        else
            timeline(dl, view, ctx, {kTimelineBox.x, kTimelineBox.y, kTimelineBox.w, kTimelineBox.h});
        selectedTake(dl, view, ctx, view.takePage == TakePage::None);
        if (grooveShown(view))
        {
            takeLine(dl, view.takes, p);
            grooveGrid(dl, view, ctx);
        }
        else
            takes(dl, view.takes, ctx);
        break;
    case Layout::Lanes:
        ownTile(dl, view, ctx, tileX(4));
        titleRow(dl, view, ctx, kLanesTop + 10, tileX(4) - tk::space[4]);
        meters(dl, view, p);
        lanes(dl, view, ctx);
        selectedTake(dl, view, ctx, false);
        takes(dl, view.takes, ctx);
        break;
    case Layout::Pads:
        decks(dl, view, ctx);
        titleRow(dl, view, ctx, kBelowTiles + 5);
        meters(dl, view, p);
        if (view.takePage == TakePage::Stems)
        {
            stemPage(dl, view, ctx);
            break;
        }
        barStrip(dl, view, ctx, {kBarStripBox.x, kBarStripBox.y, kBarStripBox.w, kBarStripBox.h});
        bigPads(dl, view, ctx, {kBigPadsBox.x, kBigPadsBox.y, kBigPadsBox.w, kBigPadsBox.h});
        break;
    case Layout::Arranger:
        decks(dl, view, ctx);
        titleRow(dl, view, ctx, kBelowTiles + 5);
        meters(dl, view, p);
        arrangerLanes(dl, view, ctx);
        break;
    }

    dl.fill({kLeft, kFooterRuleY, kRight - kLeft, static_cast<float>(tk::borderHairline)}, p.line);
    encoders(dl, view, ctx);
}
} // namespace gui::home
