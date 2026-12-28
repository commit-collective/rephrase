#include "gui/screens/home/HomeScreen.h"

#include "gui/core/FitText.h"
#include "gui/screens/home/ArrangerLanes.h"
#include "gui/screens/home/CaptureBars.h"
#include "gui/screens/home/FxChainView.h"
#include "gui/screens/home/GridLanes.h"
#include "gui/screens/home/GrooveView.h"
#include "gui/screens/home/HomeLayout.h"
#include "gui/screens/home/LaneDraw.h"
#include "gui/screens/home/LoopView.h"
#include "gui/screens/home/PadDraw.h"
#include "gui/screens/home/PadsView.h"
#include "gui/screens/home/SequenceLanes.h"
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

// The line over the miniature pads
constexpr float kCaptionY = kMiniTop - 12;
constexpr float kSideW = kMeterW / 2;
constexpr float kContentLeft = kPageBox.x, kContentRight = 528;
constexpr float kBelowTiles = kTilesTop + kTilesHeight + 6; // the first free line under the deck tiles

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
        const Box b = meterBox(frameOf(view), which);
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

// The layout selector at the right of Rephrase's own tile: A, B, C, the one in use filled.
void layoutSelector(DrawList& dl, const HomeView& view, const UiContext& ctx)
{
    const auto& p = ctx.palette;
    for (int i = 0; i < kLayouts; ++i)
    {
        const Box b = layoutBox(i);
        const RectF box{b.x, b.y, b.w, b.h};
        const bool on = view.page == HomePage::None && ! view.sampling && static_cast<int>(view.layout) == i;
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
        if (e.mark)
        {
            constexpr float kMark = 8;
            const float left = x - std::min(ctx.measure(TextStyleId::Label, e.name), width) / 2;
            dl.fill({std::round(left - kMark - tk::space[1]), kEncNameY - kMark / 2, kMark, kMark}, p.warn);
        }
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
// The note for the DJ, flush with `right`. Gives where what stands before it has to end.
float noteText(DrawList& dl, const HomeView& view, const UiContext& ctx, float y, float right)
{
    if (view.note.empty())
        return right;
    dl.text(right, y, Align::Right, TextStyleId::Caption, ctx.palette.warn, view.note);
    return right - ctx.measure(TextStyleId::Caption, view.note) - tk::space[5];
}
// The input deck and its track, as the drive it is on names it, or the input inside Rephrase, centred on `y`. The
// note for the DJ at the right.
void titleRow(DrawList& dl, const HomeView& view, const UiContext& ctx, float y, float right = kRight)
{
    using T = LinkView::Title;
    const auto& p = ctx.palette;
    const auto& link = view.link;
    right = noteText(dl, view, ctx, y, right);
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

// The selected take by its number and its own tempo, from `x`, or the one the browse knob is on, which a push selects.
// Gives where that ends, and the take, or nullptr with none selected.
struct TakeHead
{
    const TakeCell* take = nullptr;
    float end = 0;
};
TakeHead takeHead(DrawList& dl, const HomeView& view, const UiContext& ctx, float x, float y)
{
    const auto& p = ctx.palette;
    const bool browsed = view.takes.browseTake >= 0 && view.takes.browseTake != view.takes.selected;
    const int sel = browsed ? view.takes.browseTake : view.takes.selected;
    if (sel < 0 || sel >= static_cast<int>(view.takes.cells.size()) ||
        view.takes.cells[static_cast<std::size_t>(sel)].state == TakeCell::State::Empty)
    {
        dl.text(x, y, Align::Left, TextStyleId::Label, p.muted, "NO TAKE SELECTED");
        return {};
    }
    const auto& c = view.takes.cells[static_cast<std::size_t>(sel)];
    char text[24];
    std::snprintf(text, sizeof text, browsed ? "PUSH FOR TAKE %d" : "TAKE %d", sel + 1);
    dl.text(x, y, Align::Left, TextStyleId::Label, browsed ? p.text : p.accent, text);
    x += ctx.measure(TextStyleId::Label, text) + 2 * tk::space[2];
    if (c.bpm > 0)
    {
        std::snprintf(text, sizeof text, "%.1f BPM", static_cast<double>(c.bpm));
        dl.text(x, y, Align::Left, TextStyleId::Label, p.muted, text);
        x += ctx.measure(TextStyleId::Label, text) + 2 * tk::space[2];
    }
    return {&c, x};
}
// Its name, which scrolls when too long
void takeName(DrawList& dl, const UiContext& ctx, const TakeCell& c, float x, float y, float width, bool large)
{
    padName(dl, ctx, c.name.empty() ? std::string("UNNAMED") : c.name, x, y, width, true,
            c.name.empty() ? ctx.palette.muted : ctx.palette.text, large);
}
// The panel over the miniature pads: the selected take on two lines
void selectedTake(DrawList& dl, const HomeView& view, const UiContext& ctx)
{
    const float y = kPanelTop + 6;
    if (const TakeHead head = takeHead(dl, view, ctx, kPanelLeft, y); head.take != nullptr)
        takeName(dl, ctx, *head.take, kPanelLeft, y + 24, kRight - kPanelLeft, true);
}
// The same on the one line of a page without the decks' tiles, up to `right`. There the note for the DJ, else `aside`.
void takeRow(DrawList& dl, const HomeView& view, const UiContext& ctx, float right, const std::string& aside = {})
{
    right = noteText(dl, view, ctx, kSlimTitleY, right);
    if (view.note.empty() && ! aside.empty())
    {
        dl.text(right, kSlimTitleY, Align::Right, TextStyleId::Label, ctx.palette.muted, aside);
        right -= ctx.measure(TextStyleId::Label, aside) + tk::space[5];
    }
    if (const TakeHead head = takeHead(dl, view, ctx, kLeft, kSlimTitleY); head.take != nullptr)
        takeName(dl, ctx, *head.take, head.end, kSlimTitleY, right - head.end, false);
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
    if (t.barShown > 0)
        std::snprintf(text, sizeof text, "%lld.%d", static_cast<long long>(t.barShown),
                      std::clamp(static_cast<int>(t.phase) + 1, 1, 4));
    else
        std::snprintf(text, sizeof text, "-.-");
    dl.text(kBarX, kValueY, Align::Centre, TextStyleId::ValueL, t.barShown > 0 ? p.text : p.muted, text);

    const int master = view.link.masterNumber;
    const double tempo = view.link.masterTempo;
    // While Rephrase's own clock stands still, what it waits to follow
    const bool waits = view.link.clock == LinkView::Clock::Own && ! t.counting;
    const LinkView::Clock clock = waits ? view.link.source : view.link.clock;
    const bool deckLeads = clock == LinkView::Clock::Master;
    if (! deckLeads)
        std::snprintf(text, sizeof text, clock == LinkView::Clock::Midi ? "MIDI CLOCK" : "OWN CLOCK");
    else if (master != 0)
        std::snprintf(text, sizeof text, "MASTER %d", master);
    else
        std::snprintf(text, sizeof text, "NO MASTER");
    dl.text(kMasterX, kLabelY, Align::Centre, TextStyleId::Label,
            waits         ? p.muted
            : ! deckLeads ? p.text
            : master != 0 ? p.master
                          : p.muted,
            text);
    if (tempo > 0)
        std::snprintf(text, sizeof text, "%.1f", tempo);
    else
        std::snprintf(text, sizeof text, "--.-");
    const float tempoW = ctx.measure(TextStyleId::ValueL, text), unitW = ctx.measure(TextStyleId::Caption, "BPM");
    const float tempoX = std::round(kMasterX - (tempoW + tk::space[1] + unitW) / 2);
    dl.text(tempoX, kValueY, Align::Left, TextStyleId::ValueL, tempo > 0 && ! waits ? p.text : p.muted, text);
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
    if (view.track) // over either mode: a pad does something else now
        dl.fill(mode, p.accent);
    else if (! view.sampling)
        dl.stroke(mode, p.lineStrong, static_cast<float>(tk::borderHairline));
    else if (recording)
        dl.fill(mode, p.danger);
    else
        insideStroke(dl, mode, p.danger, static_cast<float>(tk::borderFocus));
    // MAIN's loop shows on every page: with one on, the takes are not what is heard
    const float modeX = mode.x + mode.w * 0.5f, modeY = mode.y + mode.h * 0.5f;
    dl.text(modeX, view.loop.on ? modeY - 8 : modeY, Align::Centre,
            view.loop.on ? TextStyleId::Label : TextStyleId::Heading, view.track ? p.onAccent : p.text,
            view.track      ? "TRACK"
            : view.sampling ? "SAMPLING"
                            : "PERFORM");
    if (view.loop.on)
    {
        if (view.loop.leaves)
            std::snprintf(text, sizeof text, "EXIT %.1f", static_cast<double>(std::max(view.loop.beatsLeft, 0.0f)));
        else
            std::snprintf(text, sizeof text, "LOOP %s", view.loop.name.c_str());
        dl.text(modeX, modeY + 9, Align::Centre, TextStyleId::Label,
                view.track                            ? p.onAccent
                : view.loop.waits || view.loop.leaves ? p.warn
                                                      : p.on,
                text);
    }
}
// A page of the selected take, under its line
void takePage(DrawList& dl, const HomeView& view, const UiContext& ctx)
{
    if (view.page == HomePage::Fx)
    {
        takeRow(dl, view, ctx, kFxWaveBox.x + kFxWaveBox.w);
        fxChainView(dl, view, ctx);
        return;
    }
    takeRow(dl, view, ctx, kRight, slicesText(view));
    if (view.page == HomePage::Slice)
        return sliceViewer(dl, view, ctx, rectOf(kSliceBox));
    sliceViewer(dl, view, ctx, rectOf(kGrooveWaveBox));
    grooveNames(dl, view, ctx);
    grooveGrid(dl, view, ctx);
}
} // namespace

void HomeScreen::build(DrawList& dl, const HomeView& view, const UiContext& ctx) const
{
    const auto& p = ctx.palette;
    dl.fill({0, 0, static_cast<float>(tk::canvasWidth), static_cast<float>(tk::canvasHeight)}, p.bg);

    header(dl, view, ctx);
    dl.fill({kLeft, kHeaderBottom, kRight - kLeft, static_cast<float>(tk::borderHairline)}, p.line);

    const Frame frame = frameOf(view);
    if (hasMeters(frame))
        meters(dl, view, p);
    if (hasTiles(frame))
    {
        decks(dl, view, ctx);
        float right = kRight;
        if (frame == Frame::Sequence)
        {
            std::string length = std::to_string(static_cast<int>(view.sequence.beats) / 4) + " BARS";
            if (view.sequence.hidden > 0)
                length = std::to_string(view.sequence.hidden) + " HIDDEN   " + length;
            dl.text(right, kBelowTiles + 5, Align::Right, TextStyleId::Label, p.muted, length);
            right -= ctx.measure(TextStyleId::Label, length) + tk::space[5];
        }
        else if (const std::string hint = frame == Frame::Capture ? captureHint(view) : ""; ! hint.empty())
        {
            dl.text(right, kBelowTiles + 5, Align::Right, TextStyleId::Label, p.muted, hint);
            right -= ctx.measure(TextStyleId::Label, hint) + tk::space[5];
        }
        titleRow(dl, view, ctx, kBelowTiles + 5, right);
    }
    switch (frame)
    {
    case Frame::Sequence:
        sequenceLanes(dl, view, ctx);
        break;
    case Frame::Take:
        takePage(dl, view, ctx);
        break;
    case Frame::Loop:
        loopPage(dl, view, ctx);
        selectedTake(dl, view, ctx);
        takes(dl, view.takes, ctx);
        break;
    case Frame::Capture:
        captureBars(dl, view, ctx);
        break;
    case Frame::Stems:
        takeRow(dl, view, ctx, kRight);
        stemPage(dl, view, ctx);
        break;
    case Frame::Pads:
        padsView(dl, view, ctx);
        break;
    case Frame::Grid:
        titleRow(dl, view, ctx, kSlimTitleY);
        gridLanes(dl, view, ctx);
        break;
    case Frame::Arranger:
        arrangerLanes(dl, view, ctx);
        break;
    }

    dl.fill({kLeft, kFooterRuleY, kRight - kLeft, static_cast<float>(tk::borderHairline)}, p.line);
    encoders(dl, view, ctx);
}
} // namespace gui::home
