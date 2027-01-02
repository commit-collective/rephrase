#include "gui/screens/home/HomeScreen.h"

#include "gui/core/FitText.h"
#include "gui/screens/home/ArrangerLanes.h"
#include "gui/screens/home/CapturePage.h"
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
#include "gui/screens/home/StartPage.h"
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

constexpr float kSideW = kMeterW / 2;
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
        const Box b = meterBox(which);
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

// A deck: its number (orange while it is the tempo master), its tempo, M for the master or SYNC, its loop in place of
// either, and the beat in the bar as four thin segments along the bottom, lit while it plays: red on the first beat,
// then white, or green while it is on air. A red frame marks the deck the input follows, in any INPUT mode.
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
    if (d.looping)
        deckLoopStack(dl, ctx, right, mid, d.loopBeats);
    else if (d.master)
        dl.text(right, mid, Align::Right, TextStyleId::Heading, p.master, "M");
    else if (d.sync)
        dl.text(right, mid, Align::Right, TextStyleId::Label, p.sync, "SYNC");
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

// The layout selector at the right of Rephrase's own tile: a letter each, the one in use filled.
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
        dl.text(box.x + box.w * 0.5f, box.y + box.h * 0.5f, Align::Centre, TextStyleId::Label,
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
        dl.text(x + kTilePad, mid + 11, Align::Left, TextStyleId::Label, p.sync, "SYNC");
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
        const auto ink = link.warns() || link.connecting() ? p.warn : p.muted;
        dl.text(x + kTilePad, mid - 7, Align::Left, TextStyleId::Label, ink, why.first);
        dl.text(x + kTilePad, mid + 8, Align::Left, TextStyleId::Label, ink, why.second);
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
                e.held       ? withAlpha(e.internal ? p.accent : p.text, 0.45f)
                : e.internal ? p.accent
                : e.dim      ? p.muted
                             : p.text,
                value);
    }
}

// The note for the DJ, flush with `right`. Gives where what stands before it has to end.
float noteText(DrawList& dl, const HomeView& view, const UiContext& ctx, float y, float right)
{
    if (view.note.empty())
        return right;
    dl.text(right, y, Align::Right, TextStyleId::BodyStrong, ctx.palette.warn, view.note);
    return right - ctx.measure(TextStyleId::BodyStrong, view.note) - tk::space[5];
}

// At the right of a view with a row for each take: how many takes have none, then `rest`. Gives where what stands
// before it has to end.
float rowsText(DrawList& dl, const UiContext& ctx, float y, int hidden, const std::string& rest = {})
{
    std::string text = hidden > 0 ? std::to_string(hidden) + " HIDDEN" : "";
    if (! text.empty() && ! rest.empty())
        text += "   ";
    text += rest;
    if (text.empty())
        return kRight;
    dl.text(kRight, y, Align::Right, TextStyleId::Label, ctx.palette.muted, text);
    return kRight - ctx.measure(TextStyleId::Label, text) - tk::space[5];
}

// The track's title and artist, from `x` to `right`
void trackName(DrawList& dl, const LinkView& link, const UiContext& ctx, float x, float y, float right)
{
    const auto& p = ctx.palette;
    const std::string title = fitted(ctx.measure, TextStyleId::Label, link.title.empty() ? "UNTITLED" : link.title,
                                     (right - x) * (link.artist.empty() ? 1.0f : 0.65f));
    dl.text(x, y, Align::Left, TextStyleId::Label, p.text, title);
    if (link.artist.empty())
        return;
    const float ax = x + ctx.measure(TextStyleId::Label, title) + tk::space[4];
    dl.text(ax, y, Align::Left, TextStyleId::Label, p.muted,
            fitted(ctx.measure, TextStyleId::Label, link.artist, right - ax));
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
        const std::string input = inputText(link.internal);
        dl.text(kLeft, y, Align::Left, TextStyleId::Label, p.accent, input);
        if (link.internal == kInputLibrary && link.titleState == T::Found)
            trackName(dl, link, ctx, kLeft + ctx.measure(TextStyleId::Label, input) + tk::space[4], y, right);
        return;
    }
    char text[64];
    if (link.followed == 0)
        std::snprintf(text, sizeof text,
                      ! link.lineIn                           ? "NO INPUT DECK"
                      : link.clock == LinkView::Clock::Master ? "LINE IN ON THE MASTER'S BEATS"
                      : link.clock == LinkView::Clock::Midi   ? "LINE IN ON THE MIDI CLOCK"
                                                              : "LINE IN ON THE OWN CLOCK");
    else
        std::snprintf(text, sizeof text, "DECK %d", link.followed);
    dl.text(kLeft, y, Align::Left, TextStyleId::Label, p.muted, text);
    const float x = kLeft + ctx.measure(TextStyleId::Label, "DECK 0") + tk::space[4];
    if (link.followed == 0)
        return;
    if (link.titleState == T::Found)
        return trackName(dl, link, ctx, x, y, right);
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

// The selected take by its number and its own tempo, from `x`. Gives where that ends, and the take, or nullptr with
// none selected.
struct TakeHead
{
    const TakeCell* take = nullptr;
    float end = 0;
};
TakeHead takeHead(DrawList& dl, const HomeView& view, const UiContext& ctx, float x, float y)
{
    const auto& p = ctx.palette;
    const int sel = view.takes.selected;
    if (sel < 0 || sel >= static_cast<int>(view.takes.cells.size()) ||
        view.takes.cells[static_cast<std::size_t>(sel)].state == TakeCell::State::Empty)
    {
        dl.text(x, y, Align::Left, TextStyleId::Label, p.muted, "NO TAKE SELECTED");
        return {};
    }
    const auto& c = view.takes.cells[static_cast<std::size_t>(sel)];
    char text[24];
    std::snprintf(text, sizeof text, "TAKE %d", sel + 1);
    takeTag(dl, ctx, x, y, Align::Left, text, true, p.text);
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
// A key of the panel in a frame, and what it does here, flush right. Gives back where the rest of the row may end.
float keyHint(DrawList& dl, const UiContext& ctx, float right, const char* key, const char* does)
{
    const auto& p = ctx.palette;
    constexpr auto kStyle = TextStyleId::Label;
    constexpr float kHigh = 18;
    dl.text(right, kSlimTitleY, Align::Right, kStyle, p.text, does);
    const float w = ctx.measure(kStyle, key) + 2 * tk::space[2];
    const RectF frame{std::round(right - ctx.measure(kStyle, does) - tk::space[2] - w), kSlimTitleY - kHigh / 2, w,
                      kHigh};
    insideStroke(dl, frame, p.text, static_cast<float>(tk::borderHairline));
    dl.text(frame.x + w * 0.5f, kSlimTitleY, Align::Centre, kStyle, p.text, key);
    return frame.x - tk::space[5];
}

// The selected take on the one line of a page without the decks' tiles, up to `right`. There the note for the DJ, else
// `aside`. `modeDoes` is what the MODE key does on the page, shown whatever the note says.
void takeRow(DrawList& dl, const HomeView& view, const UiContext& ctx, float right, const std::string& aside = {},
             const char* modeDoes = nullptr)
{
    if (modeDoes != nullptr)
        right = keyHint(dl, ctx, right, "MODE", view.shift ? "UNDO" : modeDoes);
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
    constexpr float kCueLow = 0.55f; // the flash's low half, still read as on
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
    constexpr std::int64_t kLong = 1000; // from here the large digits would run into the tempo
    const bool counts = t.barShown > 0 && view.transport.state != State::Stopped; // stopped, it is only the master's
    dl.text(kBarX, kValueY, Align::Centre, t.barShown < kLong ? TextStyleId::ValueL : TextStyleId::Heading,
            counts ? p.text : p.muted, text);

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
    const float tempoW = ctx.measure(TextStyleId::ValueL, text), unitW = ctx.measure(TextStyleId::Label, "BPM");
    const float tempoX = std::round(kMasterX - (tempoW + tk::space[1] + unitW) / 2);
    dl.text(tempoX, kValueY, Align::Left, TextStyleId::ValueL, tempo > 0 && ! waits ? p.text : p.muted, text);
    dl.text(tempoX + tempoW + tk::space[1], kValueY + 4, Align::Left, TextStyleId::Label, p.muted, "BPM");

    dl.text(kInputX, kLabelY, Align::Centre, TextStyleId::Label, p.muted, "INPUT");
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

    // CUE: filled while what plays is heard in the headphones alone, and flashing softly on the beat so it is not
    // forgotten. The beats until it turns on or off
    dl.text(kCueX, kLabelY, Align::Centre, TextStyleId::Label, view.cue == Cue::Off ? p.muted : p.cue, "CUE");
    if (view.cue == Cue::Off)
        dl.text(kCueX, kValueY, Align::Centre, TextStyleId::Heading, p.muted, "OFF");
    else if (view.cue == Cue::On)
    {
        const bool onBeat = t.barShown > 0 ? t.phase - std::floor(t.phase) < 0.5f
                                           : ::gui::theme::blinkOn(ctx.nowMs, tk::motionBlinkSlowMs);
        boxed(kCueX, "PHONES", p.bg, onBeat ? p.cue : withAlpha(p.cue, kCueLow), true);
    }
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
    const Box own = tileBox(4);
    const RectF mode{own.x, 8, kRight - own.x, kHeaderBottom - 14};
    if (view.track) // over either mode: a pad does something else now
        dl.fill(mode, p.accent);
    else if (! view.sampling)
        dl.stroke(mode, p.lineStrong, static_cast<float>(tk::borderHairline));
    else
        dl.fill(mode, p.danger);
    const float modeX = mode.x + mode.w * 0.5f, modeY = mode.y + mode.h * 0.5f;
    dl.text(modeX, view.loop.on ? modeY - 9 : modeY, Align::Centre,
            view.loop.on ? TextStyleId::Label : TextStyleId::Heading,
            view.track      ? p.onAccent
            : view.sampling ? p.bg
                            : p.text,
            view.track      ? "TRACK"
            : view.sampling ? "SAMPLING"
                            : "PERFORM");
    if (! view.loop.on)
        return;
    // MAIN's loop shows on every page, under the mode: orange while it is heard instead of the takes, and brighter up
    // to where it is. Only its outline while it waits.
    const RectF loop{mode.x, modeY, mode.w, mode.h * 0.5f};
    const std::uint32_t orange = opaque(kLoopRgb);
    dl.fill(loop, p.bg);
    if (view.loop.over())
    {
        dl.fill(loop, opaque(kLoopRgb, 0.7f));
        dl.fill({loop.x, loop.y, loop.w * std::clamp(view.loop.share(), 0.0f, 1.0f), loop.h}, orange);
    }
    else
        insideStroke(dl, loop, orange, static_cast<float>(tk::borderHairline));
    if (view.loop.leaves)
        std::snprintf(text, sizeof text, "EXIT %.1f", static_cast<double>(std::max(view.loop.beatsLeft, 0.0f)));
    else
        std::snprintf(text, sizeof text, "LOOP %s", view.loop.name.c_str());
    dl.text(modeX, loop.y + loop.h * 0.5f, Align::Centre, TextStyleId::Label, view.loop.over() ? p.bg : orange, text);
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
    takeRow(dl, view, ctx, kRight, slicesText(view), view.page == HomePage::Groove ? "RANDOMIZE" : nullptr);
    if (view.page == HomePage::Slice)
        return sliceViewer(dl, view, ctx, rectOf(kSliceBox));
    sliceViewer(dl, view, ctx, rectOf(kGrooveWaveBox));
    grooveNames(dl, view, ctx);
    grooveGrid(dl, view, ctx);
}
// The header, the knobs' strip and the lines that part them from the content
void around(DrawList& dl, const HomeView& view, const UiContext& ctx, bool knobs = true)
{
    const auto& p = ctx.palette;
    constexpr auto kLine = static_cast<float>(tk::borderHairline);
    dl.fill({0, 0, static_cast<float>(tk::canvasWidth), static_cast<float>(tk::canvasHeight)}, p.bg);
    header(dl, view, ctx);
    dl.fill({kLeft, kHeaderBottom, kRight - kLeft, kLine}, p.line);
    if (! knobs)
        return;
    dl.fill({kLeft, kFooterRuleY, kRight - kLeft, kLine}, p.line);
    encoders(dl, view, ctx);
}
} // namespace

namespace
{
// The names on one line. What is too long loses its first names, as the last says most.
std::string pathText(const UiContext& ctx, std::span<const std::string> path, float width)
{
    std::string text;
    for (std::size_t from = 0; from < path.size(); ++from)
    {
        text = from > 0 ? "... / " : "";
        for (std::size_t i = from; i < path.size(); ++i)
            text += (i > from ? " / " : "") + path[i];
        if (ctx.measure(TextStyleId::Label, text) <= width)
            break;
    }
    return fitted(ctx.measure, TextStyleId::Label, text, width);
}
} // namespace

void pageAround(DrawList& dl, const HomeView& view, const PageTitle& title, const UiContext& ctx)
{
    const auto& p = ctx.palette;
    constexpr float kY = 74;
    around(dl, view, ctx);
    dl.text(kLeft, kY, Align::Left, TextStyleId::Heading, p.text, title.title);
    const float left = kLeft + ctx.measure(TextStyleId::Heading, title.title) + tk::space[4];
    const bool busy = ! title.status.empty(), noted = ! view.note.empty();
    const std::string aside = fitted(ctx.measure, TextStyleId::Label,
                                     busy    ? title.status
                                     : noted ? view.note
                                             : title.rest,
                                     title.right - left);
    dl.text(title.right, kY, Align::Right, TextStyleId::Label, busy ? p.accent : noted ? p.warn : p.muted, aside);
    constexpr float kLeast = 80; // less says nothing
    const float room = title.right - ctx.measure(TextStyleId::Label, aside) - tk::space[4] - left;
    if (! title.path.empty() && room >= kLeast)
        dl.text(left, kY, Align::Left, TextStyleId::Label, p.muted, pathText(ctx, title.path, room));
}

void HomeScreen::build(DrawList& dl, const HomeView& view, const UiContext& ctx) const
{
    const auto& p = ctx.palette;
    const Frame frame = frameOf(view);
    around(dl, view, ctx, hasKnobs(frame));

    if (hasMeters(frame))
        meters(dl, view, p);
    if (hasTiles(frame))
    {
        decks(dl, view, ctx);
        float right = kRight;
        if (frame == Frame::Sequence)
        {
            const std::string length = std::to_string(static_cast<int>(view.sequence.beats) / 4) + " BARS";
            right = rowsText(dl, ctx, kBelowTiles + 5, view.sequence.hidden, length);
        }
        if (frame != Frame::Start) // its waveform is there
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
        loopView(dl, view, ctx);
        break;
    case Frame::Capture:
        capturePage(dl, view, ctx);
        break;
    case Frame::Start:
        startPage(dl, view, ctx);
        break;
    case Frame::Stems:
        takeRow(dl, view, ctx, kRight, "", "RANDOMIZE");
        stemPage(dl, view, ctx);
        break;
    case Frame::Pads:
        padsView(dl, view, ctx);
        break;
    case Frame::Grid:
        titleRow(dl, view, ctx, kSlimTitleY, rowsText(dl, ctx, kSlimTitleY, view.timeline.hiddenTakes));
        gridLanes(dl, view, ctx);
        break;
    case Frame::Arranger:
        arrangerLanes(dl, view, ctx);
        break;
    }
}
} // namespace gui::home
