#include "gui/screens/home/HomeScreen.h"

#include "gui/screens/home/HomeLayout.h"

#include "gui/theme/Theme.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

namespace gui::home
{
namespace
{
namespace tk = ::gui::tokens;

// The layout on the 800 x 480 lpx canvas, one lpx a pixel of the screen. Edges sit on whole pixels.
constexpr float kLeft = 40, kRight = 760;
constexpr float kHeaderY = 26, kHeaderRuleY = 52;
constexpr float kLinkY = 14, kMetersY = 40; // the header's right corner: Rephrase on the link, the system meter
constexpr float kFooterRuleY = kEncoderTop, kEncNameY = 450, kEncValueY = 467;

// The decks as Deckbench shows them, 1 to 4, then Rephrase's own tile.
constexpr float kTileTop = kTilesTop, kTileH = kTilesHeight, kTilePad = 6, kNumSize = 26;
constexpr float kTileW = kTilesWidth;
float tileX(int i)
{
    return tileBox(i).x;
}

// What the three layouts share. The input's meter is a slim column at the left edge, L and R side by side. In A and
// B the content sits between it and the miniature pads, with the transport above the pads.
constexpr float kCaptionY = 272;
constexpr float kSideW = kMeterW / 2;
constexpr float kContentLeft = kLanesBox.x, kContentRight = 528;
constexpr float kContentBottom = 430;
constexpr float kBelowTiles = 146; // the first free line under the deck tiles
constexpr float kLanesTop = 60;    // B has no tiles

std::uint32_t withAlpha(std::uint32_t c, float a)
{
    return ::gui::theme::withOpacity(c, a);
}

// The takes: the pads as they lie, pad 1 at the bottom left.
constexpr float kTakesLeft = kMiniLeft, kCellW = kMiniW, kCellH = kMiniH;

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
        const Box b = meterBox(view.layout, which);
        const bool in = which == 0;
        const Column m{b.y + kMeterLabelH, b.y + b.h};
        const std::uint32_t back = in && ! view.lineIn       ? withAlpha(p.warn, 0.4f)
                                   : in && view.inputMonitor ? withAlpha(p.cue, 0.45f)
                                                             : p.unlit;
        dl.text(b.x + b.w / 2, b.y + kMeterLabelH / 2 - 1, Align::Centre, TextStyleId::Caption,
                in && view.inputMonitor ? p.cue : p.muted, in ? "IN" : "OUT");
        dl.fill({b.x, m.top, b.w, m.bottom - m.top}, back);
        const auto& level = in ? view.lineInLevel : view.mainLevel;
        side(dl, p, m, b.x, level[0]);
        side(dl, p, m, b.x + kSideW, level[1]);
    }
}

// The system meter in the header's corner: small bars, each with a short label. The bar is grey and its line white
// while all is well, amber then red when high. CPU: all cores, the line the busiest. DSP: the average share of each
// audio period, the line the worst period of the last second. RAM: in use, the line the most since start. FRAME: a
// frame's drawing time against 16.7 ms, the line the slowest of the last second. Then the frame rate and the xruns.
// Without a draw list it only measures.
constexpr float kMeterW = 26, kMeterH = 8;

void meter(DrawList* dl, const tk::Palette& p, float& x, const UiContext& ctx, const char* label, float bar, float line,
           float amber, float red)
{
    const auto level = [&](float v, std::uint32_t fine) { return v >= red ? p.danger : v >= amber ? p.warn : fine; };
    if (dl != nullptr)
        dl->text(x, kMetersY, Align::Left, TextStyleId::Caption, p.muted, label);
    x += ctx.measure(TextStyleId::Caption, label) + tk::space[1];
    const float top = kMetersY - kMeterH * 0.5f;
    if (dl != nullptr)
    {
        dl->fill({x, top, kMeterW, kMeterH}, p.unlit);
        dl->fill({x, top, kMeterW * std::clamp(bar, 0.0f, 1.0f), kMeterH}, level(bar, p.muted));
        const float at = std::min(x + kMeterW * std::clamp(line, 0.0f, 1.0f), x + kMeterW - 2);
        dl->fill({at, top - 2, 2, kMeterH + 4}, level(line, p.text));
    }
    x += kMeterW + tk::space[2];
}

float systemMeter(DrawList* dl, const SystemView& s, float x, const UiContext& ctx)
{
    const auto& p = ctx.palette;
    meter(dl, p, x, ctx, "CPU", s.cpu, s.busiestCore, 0.75f, 0.9f);
    meter(dl, p, x, ctx, "DSP", s.dsp, s.dspPeak, 0.6f, 0.85f);
    const float total = s.ramTotalMb > 0 ? s.ramTotalMb : 1;
    meter(dl, p, x, ctx, "RAM", s.ramUsedMb / total, s.ramPeakMb / total, 0.8f, 0.9f);
    constexpr float kFrameMs = 1000.0f / 60.0f;
    meter(dl, p, x, ctx, "FRM", s.frameMs / kFrameMs, s.frameMaxMs / kFrameMs, 0.75f, 1.0f);
    char text[24];
    std::snprintf(text, sizeof text, "%.0f FPS", static_cast<double>(s.fps));
    if (dl != nullptr)
        dl->text(x, kMetersY, Align::Left, TextStyleId::Caption, s.fps > 0 && s.fps < 55 ? p.warn : p.muted, text);
    x += ctx.measure(TextStyleId::Caption, "00 FPS") + tk::space[2];
    std::snprintf(text, sizeof text, "XRUN %llu", static_cast<unsigned long long>(s.xruns));
    if (dl != nullptr)
        dl->text(x, kMetersY, Align::Left, TextStyleId::Caption, s.xrunLately ? p.warn : p.muted, text);
    return x + ctx.measure(TextStyleId::Caption, text);
}

// Rephrase's own place on the link, at the right of the header. Returns where its text starts.
float linkStatus(DrawList& dl, const LinkView& link, const UiContext& ctx)
{
    const auto& p = ctx.palette;
    using Phase = LinkView::Phase;
    char text[96];
    switch (link.phase)
    {
    case Phase::Off:
        std::snprintf(text, sizeof text, "PRO DJ LINK OFF");
        break;
    case Phase::NoNetwork:
        std::snprintf(text, sizeof text, "PRO DJ LINK \xC2\xB7 NO NETWORK");
        break;
    case Phase::NoCable:
        std::snprintf(text, sizeof text, "PRO DJ LINK \xC2\xB7 NO CABLE");
        break;
    case Phase::Addressing:
        std::snprintf(text, sizeof text, "PRO DJ LINK \xC2\xB7 ADDRESS...");
        break;
    case Phase::Listening:
        std::snprintf(text, sizeof text, "PRO DJ LINK \xC2\xB7 LISTENING");
        break;
    case Phase::NoNumber:
        std::snprintf(text, sizeof text, "PRO DJ LINK \xC2\xB7 NO FREE NUMBER");
        break;
    case Phase::On:
        std::snprintf(text, sizeof text, "PRO DJ LINK \xC2\xB7 AS %d \xC2\xB7 %u.%u.%u.%u", link.number,
                      link.address[0], link.address[1], link.address[2], link.address[3]);
        break;
    }
    const bool warn = link.phase == Phase::NoNetwork || link.phase == Phase::NoNumber || link.phase == Phase::NoCable;
    dl.text(kRight, kLinkY, Align::Right, TextStyleId::Caption, warn ? p.warn : p.muted, text);
    return kRight - ctx.measure(TextStyleId::Caption, text);
}

// A tile's frame and its number box. The input deck is framed in violet.
// An outline drawn wholly inside `r`: a stroke grows out by half its width, so it goes in by as much
void insideStroke(DrawList& dl, const RectF& r, std::uint32_t argb, float width)
{
    const float half = width * 0.5f;
    dl.stroke({r.x + half, r.y + half, r.w - width, r.h - width}, argb, width);
}

void tileFrame(DrawList& dl, const tk::Palette& p, float x, bool input)
{
    const RectF r{x, kTileTop, kTileW, kTileH};
    if (input)
    {
        dl.fill(r, p.surface);
        insideStroke(dl, r, p.danger, static_cast<float>(tk::borderFocus)); // the input deck: red, as REC
    }
    else
        dl.stroke(r, p.line, static_cast<float>(tk::borderHairline));
}

void numberBox(DrawList& dl, float x, std::string_view label, std::uint32_t fill, std::uint32_t colour, bool filled)
{
    const RectF n{x + kTilePad, kTileTop + kTilePad, kNumSize, kNumSize};
    if (filled)
        dl.fill(n, fill);
    else
        dl.stroke(n, fill, static_cast<float>(tk::borderHairline));
    dl.text(n.x + kNumSize * 0.5f, n.y + kNumSize * 0.5f, Align::Centre, TextStyleId::Label, colour, label);
}

// A deck: its number (filled orange while it is the tempo master, white while it plays), its model, its tempo, its
// beat in the bar, MASTER or SYNC, and a green line at the bottom while it is on air. A red outline marks the deck the
// input follows, in any INPUT mode.
void deckTile(DrawList& dl, const UiContext& ctx, float x, int number, const LinkView::Deck& d, bool input)
{
    const auto& p = ctx.palette;
    tileFrame(dl, p, x, input);
    char text[24];
    std::snprintf(text, sizeof text, "%d", number);
    if (! d.present)
        numberBox(dl, x, text, p.line, p.muted, false);
    else if (d.master)
        numberBox(dl, x, text, p.master, p.bg, true);
    else if (d.playing)
        numberBox(dl, x, text, p.text, p.bg, true);
    else
        numberBox(dl, x, text, p.lineStrong, p.text, false);
    const float rowOne = kTileTop + kTilePad + kNumSize * 0.5f, right = x + kTileW - kTilePad;
    dl.text(x + kTilePad * 2 + kNumSize, rowOne, Align::Left, TextStyleId::Caption, d.present ? p.text : p.muted,
            d.present ? std::string_view(d.model.data()) : std::string_view("NO DECK"));
    if (! d.present)
        return;
    const float rowTwo = kTileTop + 46;
    if (d.hasStatus && d.tempo > 0)
    {
        std::snprintf(text, sizeof text, "%.1f", d.tempo);
        dl.text(x + kTilePad, rowTwo, Align::Left, TextStyleId::ValueS, p.text, text);
        dl.text(x + kTilePad + ctx.measure(TextStyleId::ValueS, text) + tk::space[1], rowTwo, Align::Left,
                TextStyleId::Caption, p.muted, "BPM");
    }
    else
        dl.text(x + kTilePad, rowTwo, Align::Left, TextStyleId::ValueS, p.muted, "--.-");
    if (d.master)
        dl.text(right, rowTwo, Align::Right, TextStyleId::Caption, p.master, "MASTER");
    else if (d.sync)
        dl.text(right, rowTwo, Align::Right, TextStyleId::Caption, p.sync, "SYNC");
    // The beat in the bar: four small squares, beat 1 white, the others grey, lit while it plays.
    constexpr float kSquare = 8, kSquareGap = 3;
    for (int b = 1; b <= 4; ++b)
    {
        const RectF q{x + kTilePad + static_cast<float>(b - 1) * (kSquare + kSquareGap), kTileTop + kTileH - 18,
                      kSquare, kSquare};
        if (d.playing && d.barBeat == b)
            dl.fill(q, b == 1 ? p.text : p.muted);
        else
            dl.stroke(q, p.line, static_cast<float>(tk::borderHairline));
    }
    if (d.onAir)
        dl.fill({x + 1, kTileTop + kTileH - 3, kTileW - 2, 3}, p.on);
}

// Rephrase's own tile: its number on the link, its transport, and SYNC, which it always is.
void ownTile(DrawList& dl, const HomeView& view, const UiContext& ctx, float x)
{
    const auto& p = ctx.palette;
    tileFrame(dl, p, x, false);
    char text[8];
    if (view.link.phase == LinkView::Phase::On)
        std::snprintf(text, sizeof text, "%d", view.link.number);
    else
        std::snprintf(text, sizeof text, "-");
    using State = TransportView::State;
    const State state = view.transport.state;
    numberBox(dl, x, text, state == State::Playing ? p.text : p.lineStrong, state == State::Playing ? p.bg : p.text,
              state == State::Playing);
    dl.text(x + kTilePad * 2 + kNumSize, kTileTop + kTilePad + kNumSize * 0.5f, Align::Left, TextStyleId::Caption,
            p.text, "REPHRASE");
    const float rowTwo = kTileTop + 46;
    switch (state)
    {
    case State::Playing:
        dl.text(x + kTilePad, rowTwo, Align::Left, TextStyleId::Label, p.on, "PLAYING");
        break;
    case State::Starting:
        dl.text(x + kTilePad, rowTwo, Align::Left, TextStyleId::Label,
                ::gui::theme::blinkOn(ctx.nowMs, tk::motionBlinkFastMs) ? p.text : p.muted, "NEXT BAR");
        break;
    case State::Stopped:
        dl.text(x + kTilePad, rowTwo, Align::Left, TextStyleId::Label, p.muted, "STOPPED");
        break;
    case State::Paused:
        dl.text(x + kTilePad, rowTwo, Align::Left, TextStyleId::Label, p.warn, "PAUSED");
        break;
    }
    dl.text(x + kTileW - kTilePad, kTileTop + kTileH - 14, Align::Right, TextStyleId::Caption, p.sync, "SYNC");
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
        deckTile(dl, ctx, tileX(n - 1), n, link.decks[static_cast<std::size_t>(n - 1)], link.followed == n);
    ownTile(dl, view, ctx, tileX(4));
    if (view.browseDeck >= 1 && view.browseDeck <= 4)
        browseMark(dl, {tileX(view.browseDeck - 1), kTileTop, kTileW, kTileH}, ctx.palette);
}

std::string fitted(const UiContext& ctx, TextStyleId style, const std::string& text, float width);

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
        dl.text(x, kEncNameY, Align::Centre, TextStyleId::Caption, p.muted,
                fitted(ctx, TextStyleId::Caption, e.name, width));
        dl.text(x, kEncValueY, Align::Centre, TextStyleId::Label, e.dim ? p.muted : p.text,
                fitted(ctx, TextStyleId::Label, e.value, width));
    }
}

// What the armed or recording take does, over the pads. Else what a pad does.
void takeLine(DrawList& dl, const TakesView& t, const tk::Palette& p)
{
    using S = TakeCell::State;
    char text[64];
    if (t.focus < 0)
    {
        dl.text(kRight, kCaptionY, Align::Right, TextStyleId::Caption, t.phonesPage ? p.cue : p.muted, t.hint);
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
    if (c.state == S::Armed && c.waiting)
        std::snprintf(text, sizeof text, "%d \xC2\xB7 WAITING FOR BEATS", t.focus + 1);
    else if (c.state == S::Armed)
        std::snprintf(text, sizeof text, "%d \xC2\xB7 IN %.1f BEATS", t.focus + 1, static_cast<double>(c.waitBeats));
    else
        std::snprintf(text, sizeof text, "%d \xC2\xB7 REC %.1f / %d", t.focus + 1,
                      static_cast<double>(c.progress * static_cast<float>(c.beats)), c.beats);
    dl.text(kRight, kCaptionY, Align::Right, TextStyleId::Caption, p.text, text);
}

// The look of a pad (PadLook): its fill, its frame and the colour of what is written on it. A flash shows the look it
// goes to, then the one it leaves.
struct PadColours
{
    std::uint32_t fill = 0, frame = 0, text = 0;
    float frameWidth = 1;
};
PadColours padColours(PadLook look, const UiContext& ctx, float fillAlpha)
{
    const auto& p = ctx.palette;
    const bool fast = ::gui::theme::blinkOn(ctx.nowMs, tk::motionBlinkFastMs);
    const bool slow = ::gui::theme::blinkOn(ctx.nowMs, tk::motionBlinkSlowMs);
    const auto hair = static_cast<float>(tk::borderHairline), focus = static_cast<float>(tk::borderFocus);
    const PadColours stopped{p.surface, p.muted, p.muted, hair},
        playing{withAlpha(p.on, fillAlpha), p.on, p.text, focus};
    switch (look)
    {
    case PadLook::Empty:
        return {0, p.line, p.muted, hair};
    case PadLook::Armed:
        return {0, slow ? p.danger : p.line, p.danger, focus};
    case PadLook::Recording:
        return {withAlpha(p.danger, fillAlpha), p.danger, p.text, focus};
    case PadLook::Stopped:
        return stopped;
    case PadLook::Starting:
        return fast ? playing : stopped;
    case PadLook::Playing:
        return playing;
    case PadLook::Stopping:
        return fast ? stopped : playing;
    }
    return stopped;
}

// In the headphones: a corner of the PHONES colour
void phonesMark(DrawList& dl, const RectF& r, float size, const tk::Palette& p)
{
    dl.fill({r.x + r.w - size, r.y, size, size}, p.cue);
}

// One pad's take: its number, its length and its look (PadLook), with a bar at the bottom: how far it recorded, or
// how far it is through its loop as it plays. A take off the deck's tempo says it.
void cell(DrawList& dl, const TakeCell& c, int pad, float x, float y, const UiContext& ctx)
{
    using S = TakeCell::State;
    const auto& p = ctx.palette;
    const RectF r{x, y, kCellW, kCellH};
    const PadLook look = padLook(c);
    const PadColours k = padColours(look, ctx, 0.85f);
    if (k.fill != 0)
        dl.fill(r, k.fill);
    dl.stroke(r, k.frame, k.frameWidth);
    const bool again = c.state == S::Playing && c.next != S::Empty;
    if (look == PadLook::Recording)
        dl.fill({x, y + kCellH - 4, kCellW * std::clamp(again ? c.nextProgress : c.progress, 0.0f, 1.0f), 4}, p.text);
    else if (c.state == S::Playing)
        dl.fill({x, y + kCellH - 3, kCellW * std::clamp(c.progress, 0.0f, 1.0f), 3}, withAlpha(k.text, 0.7f));
    if (c.state == S::Playing && c.inPhones)
        phonesMark(dl, r, 7, p);
    char text[16];
    std::snprintf(text, sizeof text, "%d", pad);
    dl.text(x + tk::space[2], y + 10, Align::Left, TextStyleId::Caption, k.text, text);
    if (c.state == S::Empty)
    {
        if (! c.notice.empty()) // why a take could not be made, for a moment
            dl.text(x + kCellW * 0.5f, y + 22, Align::Centre, TextStyleId::Caption, p.warn, c.notice);
        return;
    }
    if (c.beats > 0)
    {
        std::snprintf(text, sizeof text, "%d", c.beats);
        dl.text(x + kCellW - tk::space[2] - (c.inPhones ? 7 : 0), y + 10, Align::Right, TextStyleId::Caption, k.text,
                text);
    }
    if (c.tempoOff)
        dl.text(x + kCellW * 0.5f, y + 22, Align::Centre, TextStyleId::Caption, p.warn, "TEMPO");
}

void takes(DrawList& dl, const TakesView& t, const UiContext& ctx)
{
    takeLine(dl, t, ctx.palette);
    for (int i = 0; i < 16; ++i)
    {
        const Box b = miniPadBox(i);
        cell(dl, t.cells[static_cast<std::size_t>(i)], i + 1, b.x, b.y, ctx);
        if (i == t.selected && t.cells[static_cast<std::size_t>(i)].state != TakeCell::State::Empty)
            dl.stroke({b.x - 2, b.y - 2, b.w + 4, b.h + 4}, ctx.palette.accent, static_cast<float>(tk::borderFocus));
        if (i == t.browseTake)
            browseMark(dl, {b.x, b.y, b.w, b.h}, ctx.palette);
    }
}
// Cut to fit `width`, with an ellipsis, on a code point's boundary: the longest start that fits, found by halving.
std::string fitted(const UiContext& ctx, TextStyleId style, const std::string& text, float width)
{
    if (ctx.measure(style, text) <= width)
        return text;
    std::vector<std::size_t> cuts; // where each code point starts
    for (std::size_t i = 0; i < text.size(); ++i)
        if ((static_cast<unsigned char>(text[i]) & 0xC0) != 0x80)
            cuts.push_back(i);
    std::size_t fits = 0, over = cuts.size(); // the first `fits` code points fit, the first `over` do not
    while (over - fits > 1)
    {
        const std::size_t mid = (fits + over) / 2;
        if (ctx.measure(style, text.substr(0, cuts[mid]) + "...") <= width)
            fits = mid;
        else
            over = mid;
    }
    return fits == 0 ? std::string("...") : text.substr(0, cuts[fits]) + "...";
}

// The input deck and its track, as the drive it is on names it, centred on `y`. The note for the DJ at the right.
void titleRow(DrawList& dl, const HomeView& view, const UiContext& ctx, float y)
{
    using T = LinkView::Title;
    const auto& p = ctx.palette;
    const auto& link = view.link;
    float right = kRight;
    if (! view.note.empty())
    {
        dl.text(kRight, y, Align::Right, TextStyleId::Caption, p.warn, view.note);
        right -= ctx.measure(TextStyleId::Caption, view.note) + tk::space[5];
    }
    char text[64];
    if (link.followed == 0)
        std::snprintf(text, sizeof text, "NO INPUT DECK");
    else
        std::snprintf(text, sizeof text, "DECK %d", link.followed);
    dl.text(kLeft, y, Align::Left, TextStyleId::Caption, p.muted, text);
    const float x = kLeft + ctx.measure(TextStyleId::Caption, "DECK 0") + tk::space[4];
    if (link.followed == 0)
        return;
    if (link.titleState == T::Found)
    {
        const std::string title = fitted(ctx, TextStyleId::Label, link.title.empty() ? "UNTITLED" : link.title,
                                         (right - x) * (link.artist.empty() ? 1.0f : 0.65f));
        dl.text(x, y, Align::Left, TextStyleId::Label, p.text, title);
        if (link.artist.empty())
            return;
        const float ax = x + ctx.measure(TextStyleId::Label, title) + tk::space[4];
        dl.text(ax, y, Align::Left, TextStyleId::Label, p.muted,
                fitted(ctx, TextStyleId::Label, link.artist, right - ax));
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

// The time axis across a box: now fixed at the share of the span behind it, the beats evenly spaced.
struct Axis
{
    float nowX, perBeat;
    float x(float beats) const { return nowX + beats * perBeat; }
};

Axis axisOf(const TimelineView& t, const RectF& r)
{
    const float span = t.backBeats + t.aheadBeats;
    return {std::round(r.x + r.w * t.backBeats / span), r.w / span};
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

// The input's loudness in the past, mirrored on the box's centre line.
// Which side of a box's centre line a waveform takes: both, mirrored, or one of them. Where a deck's track and LINE IN
// share a box, the track is above the line and LINE IN below: what the deck plays over what came in.
enum class Half : std::uint8_t
{
    Both,
    Up,
    Down,
};

void waveColumn(DrawList& dl, float x, const RectF& r, float level, Half half, std::uint32_t ink)
{
    const float mid = r.y + r.h * 0.5f;
    const float h = std::max(level * r.h * 0.45f, 0.5f);
    switch (half)
    {
    case Half::Both:
        dl.fill({x, mid - h, 1, 2 * h}, ink);
        break;
    case Half::Up:
        dl.fill({x, mid - h, 1, h}, ink);
        break;
    case Half::Down:
        dl.fill({x, mid, 1, h}, ink);
        break;
    }
}

void pastWave(DrawList& dl, const tk::Palette& p, const TimelineView& t, const Axis& a, const RectF& r,
              Half half = Half::Both)
{
    const std::uint32_t ink = withAlpha(p.text, 0.7f);
    const int shown = static_cast<int>(a.nowX - r.x);
    for (int px = 0; px < shown; ++px)
    {
        const int at = static_cast<int>(static_cast<float>(px) * static_cast<float>(t.widthPx) / r.w);
        if (at >= t.nowPx)
            break;
        waveColumn(dl, r.x + static_cast<float>(px), r, t.past[static_cast<std::size_t>(at)], half, ink);
    }
}

// A deck's track, past and ahead, from its analysis: blue, brighter ahead of now where it is still to come.
void trackWave(DrawList& dl, const tk::Palette& p, const TimelineView& t, const TimelineView::Lane& l, const Axis& a,
               const RectF& r, Half half = Half::Both)
{
    if (! l.hasWave)
        return;
    const std::uint32_t past = withAlpha(p.sync, 0.45f), ahead = withAlpha(p.sync, 0.9f);
    for (int px = 0; px < static_cast<int>(r.w); ++px)
    {
        const int at =
            std::min(static_cast<int>(static_cast<float>(px) * static_cast<float>(t.widthPx) / r.w), t.widthPx - 1);
        const float x = r.x + static_cast<float>(px);
        waveColumn(dl, x, r, l.wave[static_cast<std::size_t>(at)], half, x < a.nowX ? past : ahead);
    }
}

// The input deck's lane, when it is on the link.
const TimelineView::Lane* inputLane(const TimelineView& t)
{
    for (int i = 0; i < t.laneCount; ++i)
        if (t.lanes[static_cast<std::size_t>(i)].input)
            return &t.lanes[static_cast<std::size_t>(i)];
    return nullptr;
}

void playhead(DrawList& dl, const tk::Palette& p, const Axis& a, float top, float bottom)
{
    dl.fill({a.nowX - 1, top, 2, bottom - top}, p.text);
    dl.fill({a.nowX - 4, top, 8, 3}, p.text);
}

// A take's waveform over a box: each pixel the part of the round it plays there.
// The part of a take its round plays, as shares of the whole take: from its START, as long as LENGTH says
float roundShare(const TakeCell& c)
{
    return c.beats > 0 && c.roundBeats > 0 ? std::clamp(c.roundBeats / static_cast<float>(c.beats), 0.0f, 1.0f) : 1.0f;
}
float wrapShare(float x)
{
    x = std::fmod(x, 1.0f);
    return x < 0 ? x + 1 : x;
}

// The take's rounds as it plays them, one after the other from `roundFrom`: each the part of the take its round reads
void takeWave(DrawList& dl, const TakeCell& cell, const RectF& r, float roundFrom, float pixelsPerRound,
              std::uint32_t colour)
{
    const float round = std::max(pixelsPerRound, 1.0f);
    const float share = roundShare(cell);
    for (int i = 0; static_cast<float>(i) < r.w; ++i)
    {
        const float x = r.x + static_cast<float>(i);
        // POSITION moves the audio inside the round: what plays here is that much earlier in the take
        const float at = wrapShare(cell.roundStart +
                                   wrapShare(wrapShare((x - roundFrom) / round) - cell.positionShare / share) * share);
        const auto k = std::min(static_cast<std::size_t>(at * TakeCell::kOverview),
                                static_cast<std::size_t>(TakeCell::kOverview - 1));
        const float h = std::max(cell.overview[k] * (r.h * 0.5f - 1), 0.5f);
        dl.fill({x, r.y + r.h * 0.5f - h, 1, 2 * h}, colour);
    }
}

// The whole take across `r`, the part its round plays in `colour` and the rest in `dim`
void wholeWave(DrawList& dl, const TakeCell& cell, const RectF& r, std::uint32_t colour, std::uint32_t dim)
{
    const float share = roundShare(cell);
    for (int i = 0; static_cast<float>(i) < r.w; ++i)
    {
        const float x = r.x + static_cast<float>(i);
        const float at = (x - r.x) / std::max(r.w, 1.0f);
        const float into = wrapShare(at - cell.roundStart);
        const bool plays = into < share;
        // In its round, POSITION moves the audio: what plays here is that much earlier in the take, around the round
        const float from =
            plays ? wrapShare(cell.roundStart + wrapShare((into - cell.positionShare) / share) * share) : at;
        const auto k = std::min(static_cast<std::size_t>(from * TakeCell::kOverview),
                                static_cast<std::size_t>(TakeCell::kOverview - 1));
        const float h = std::max(cell.overview[k] * (r.h * 0.5f - 1), 0.5f);
        dl.fill({x, r.y + r.h * 0.5f - h, 1, 2 * h}, plays ? colour : dim);
    }
}
// Where the take plays now across the whole take of `r`: it runs through its round and goes back to its start
float playheadX(const TakeCell& cell, const RectF& r)
{
    return r.x + r.w * wrapShare(cell.roundStart + std::clamp(cell.progress, 0.0f, 1.0f) * roundShare(cell));
}

// The takes' clips in `rows`, a row for each take by pad, stretched to fill it: green on air, cyan in the headphones,
// white while cut. Where a take was cut is also tinted over `cutBand`, the waveform it came from. A row too thin for
// a name keeps its pad's number.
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
        const std::uint32_t colour = c.kind == K::Plays || c.kind == K::Cut ? (c.onMain ? p.on : p.cue) : p.text;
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
                     a.x(c.roundStart), round * a.perBeat, withAlpha(colour, alpha * 0.6f));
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
            dl.text(x0 + 3, y + rowH * 0.5f, Align::Left, TextStyleId::Caption, c.kind == K::Recording ? p.bg : p.text,
                    fitted(ctx, TextStyleId::Caption, label, x1 - x0 - 6));
        }
    }
}

// A: one big timeline. The input's waveform over the master's bars, the takes' rows under it.
void timeline(DrawList& dl, const HomeView& view, const UiContext& ctx, const RectF& r)
{
    const auto& p = ctx.palette;
    const auto& t = view.timeline;
    const Axis a = axisOf(t, r);
    // The input's lane at the top, a quarter of the height or more while SAMPLING, then the takes' rows: the same
    // bars and now
    constexpr float kGap = 6;
    const float waveH = std::round(r.h * inputLaneShare(view.sampling));
    const RectF wave{r.x, r.y, r.w, waveH}, rows{r.x, r.y + waveH + kGap, r.w, r.h - waveH - kGap};
    dl.fill(wave, p.unlit);
    dl.fill(rows, p.unlit);
    if (t.beats)
    {
        beatGrid(dl, p, t, a, wave, t.phase, t.bar);
        beatGrid(dl, p, t, a, rows, t.phase, t.bar);
    }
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
        dl.text(x + 3, wave.y + 8, Align::Left, TextStyleId::Caption, p.warn, deck);
    }
    // The input deck's track above the centre line, LINE IN below it. LINE IN alone takes both sides
    const auto* input = inputLane(t);
    const bool track = input != nullptr && input->hasWave;
    if (track)
        trackWave(dl, p, t, *input, a, wave, Half::Up);
    pastWave(dl, p, t, a, wave, track ? Half::Down : Half::Both);
    clipRows(dl, view, ctx, a, rows, wave);
    playhead(dl, p, a, r.y, r.y + r.h);
}

// B: a lane for each deck on the link, its own bars on the master's time, then Rephrase's output in a lane of its own:
// what it plays on MAIN. Each lane shows its deck's track, and the input deck's lane LINE IN under it. A touch on a
// deck's lane makes it the input (app/Home).
void lanes(DrawList& dl, const HomeView& view, const UiContext& ctx)
{
    const auto& p = ctx.palette;
    const auto& t = view.timeline;
    const RectF r{kLanesBox.x, kLanesBox.y, kLanesBox.w, kLanesBox.h};
    const Axis a = axisOf(t, r);
    constexpr float kLabelH = 14;
    const int n = t.laneCount;
    if (n == 0)
        dl.text(r.x + r.w * 0.5f, r.y + (r.h - outputLaneHeight()) * 0.5f, Align::Centre, TextStyleId::Label, p.muted,
                "NO DECKS ON THE LINK");
    char text[48];
    for (int i = 0; i < n; ++i)
    {
        const auto& l = t.lanes[static_cast<std::size_t>(i)];
        const auto& d = view.link.decks[static_cast<std::size_t>(l.number - 1)];
        const Box b = laneBox(i, n);
        const RectF lane{b.x, b.y, b.w, b.h};
        dl.fill(lane, p.unlit);
        const RectF body{lane.x, lane.y + kLabelH, lane.w, lane.h - kLabelH};
        if (l.beats)
            beatGrid(dl, p, t, a, body, l.phase, l.bar, l.beatScale);
        trackWave(dl, p, t, l, a, body, l.input ? Half::Up : Half::Both);
        if (l.input)
        {
            pastWave(dl, p, t, a, body, l.hasWave ? Half::Down : Half::Both);
            insideStroke(dl, lane, p.danger, static_cast<float>(tk::borderFocus)); // the input deck: red, as REC
        }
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
    }
    // Rephrase's output: what it played on MAIN, up to now
    const Box o = outputLaneBox();
    const RectF out{o.x, o.y, o.w, o.h};
    dl.fill(out, p.unlit);
    const RectF body{out.x, out.y + kLabelH, out.w, out.h - kLabelH};
    if (t.beats)
        beatGrid(dl, p, t, a, body, t.phase, t.bar);
    const std::uint32_t ink = withAlpha(p.on, 0.85f);
    for (int px = 0; px < static_cast<int>(a.nowX - body.x); ++px)
    {
        const int at = static_cast<int>(static_cast<float>(px) * static_cast<float>(t.widthPx) / body.w);
        if (at >= t.nowPx)
            break;
        waveColumn(dl, body.x + static_cast<float>(px), body, t.output[static_cast<std::size_t>(at)], Half::Both, ink);
    }
    dl.text(out.x + 4, out.y + kLabelH * 0.5f + 1, Align::Left, TextStyleId::Caption, p.text, "REPHRASE ON MAIN");
    playhead(dl, p, a, r.y, r.y + r.h);
}

// C: a strip of the master's bars over the big pads, with the input deck's track and LINE IN as in A.
void barStrip(DrawList& dl, const HomeView& view, const UiContext& ctx, const RectF& r)
{
    const auto& p = ctx.palette;
    const auto& t = view.timeline;
    const Axis a = axisOf(t, r);
    dl.fill(r, p.unlit);
    if (t.beats)
        beatGrid(dl, p, t, a, r, t.phase, t.bar);
    const auto* input = inputLane(t);
    const bool track = input != nullptr && input->hasWave;
    if (track)
        trackWave(dl, p, t, *input, a, r, Half::Up);
    pastWave(dl, p, t, a, r, track ? Half::Down : Half::Both);
    playhead(dl, p, a, r.y, r.y + r.h);
}

// C: the pads as they lie, big, each with its take's waveform, its length and its state.
void bigPads(DrawList& dl, const HomeView& view, const UiContext& ctx, const RectF& r)
{
    using S = TakeCell::State;
    const auto& p = ctx.palette;
    char text[48];
    for (int i = 0; i < 16; ++i)
    {
        const auto& c = view.takes.cells[static_cast<std::size_t>(i)];
        const Box b = bigPadBox({r.x, r.y, r.w, r.h}, i);
        const RectF cell{b.x, b.y, b.w, b.h};
        if (i == view.takes.selected && c.state != TakeCell::State::Empty) // the selected take, outlined
            dl.stroke({cell.x - 3, cell.y - 3, cell.w + 6, cell.h + 6}, p.accent, static_cast<float>(tk::borderFocus));
        if (i == view.takes.browseTake)
            browseMark(dl, cell, p);
        const PadLook look = padLook(c);
        const PadColours k = padColours(look, ctx, 0.45f);
        const std::uint32_t colour = k.text;
        const float top = cell.y + 11, bottom = cell.y + cell.h - 10;
        if (k.fill != 0)
            dl.fill(cell, k.fill);
        dl.stroke(cell, k.frame, k.frameWidth);
        const bool again = c.state == S::Playing && c.next != S::Empty; // a new take of it records
        std::string_view state;
        if (c.state == S::Playing)
        {
            const RectF band{cell.x + 4, top + 8, cell.w - 8, bottom - top - 16};
            wholeWave(dl, c, band, withAlpha(p.text, 0.8f), withAlpha(p.text, 0.25f));
            if (c.launchBeats < 0)
                dl.fill({playheadX(c, band) - 1, band.y, 2, band.h}, p.text);
            if (c.inPhones)
                phonesMark(dl, cell, 12, p);
        }
        switch (look)
        {
        case PadLook::Empty:
            if (! c.notice.empty()) // why a take could not be made, for a moment
                dl.text(cell.x + cell.w * 0.5f, cell.y + cell.h * 0.5f, Align::Centre, TextStyleId::Label, p.warn,
                        c.notice);
            break;
        case PadLook::Armed:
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
            const int beats = again ? c.nextBeats : c.beats;
            dl.fill({cell.x, cell.y + cell.h - 4, cell.w * done, 4}, p.text);
            std::snprintf(text, sizeof text, "REC %.1f / %d", static_cast<double>(done * static_cast<float>(beats)),
                          beats);
            state = text;
            break;
        }
        case PadLook::Stopped:
            state = "STOPPED";
            break;
        case PadLook::Starting:
            std::snprintf(text, sizeof text, "STARTS IN %.1f", static_cast<double>(std::max(c.launchBeats, 0.0f)));
            state = text;
            break;
        case PadLook::Playing:
            state = "PLAYING";
            break;
        case PadLook::Stopping:
            state = "STOPS AT THE BAR";
            break;
        }
        char number[8];
        std::snprintf(number, sizeof number, "%d", i + 1);
        dl.text(cell.x + 6, top, Align::Left, TextStyleId::Label, c.state == S::Empty ? p.muted : colour, number);
        if (c.state == S::Empty)
            continue;
        float nameRight = cell.x + cell.w - 6 - (c.state == S::Playing && c.inPhones ? 12 : 0);
        if (c.beats > 0)
        {
            char beats[24];
            std::snprintf(beats, sizeof beats, "%s%s", beatsText(static_cast<float>(c.beats)).c_str(),
                          c.tempoScale > 1.5f    ? " x2"
                          : c.tempoScale < 0.75f ? " /2"
                                                 : "");
            dl.text(nameRight, top, Align::Right, TextStyleId::Caption, colour, beats);
            nameRight -= ctx.measure(TextStyleId::Caption, beats) + tk::space[3];
        }
        if (! c.name.empty())
        {
            const float nameX = cell.x + 6 + ctx.measure(TextStyleId::Label, number) + tk::space[3];
            dl.text(nameX, top, Align::Left, TextStyleId::Caption, p.text,
                    fitted(ctx, TextStyleId::Caption, c.name, nameRight - nameX));
        }
        dl.text(cell.x + 6, bottom, Align::Left, TextStyleId::Caption, colour, state);
        if (c.tempoOff)
            dl.text(cell.x + cell.w - 6, bottom, Align::Right, TextStyleId::Caption, p.warn, "TEMPO");
    }
}

// Rephrase's transport, large, over the miniature pads in A and B: PLAYING, STOPPED or the beats until it plays, and
// the master's tempo.
void transportBox(DrawList& dl, const HomeView& view, const UiContext& ctx, const RectF& r)
{
    using State = TransportView::State;
    const auto& p = ctx.palette;
    char text[32];
    const float y = r.y + 18;
    switch (view.transport.state)
    {
    case State::Playing:
        dl.text(r.x, y, Align::Left, TextStyleId::Title, p.on, "PLAYING");
        break;
    case State::Stopped:
        dl.text(r.x, y, Align::Left, TextStyleId::Title, p.muted, "STOPPED");
        break;
    case State::Paused:
        dl.text(r.x, y, Align::Left, TextStyleId::Title, p.warn, "PAUSED");
        break;
    case State::Starting:
        std::snprintf(text, sizeof text, "IN %.1f", static_cast<double>(std::max(view.transport.startBeats, 0.0f)));
        dl.text(r.x, y, Align::Left, TextStyleId::Title,
                ::gui::theme::blinkOn(ctx.nowMs, tk::motionBlinkFastMs) ? p.text : p.muted, text);
        break;
    }
    int master = 0;
    for (int n = 1; n <= 4; ++n)
        if (view.link.decks[static_cast<std::size_t>(n - 1)].master)
            master = n;
    if (master != 0 && view.link.decks[static_cast<std::size_t>(master - 1)].tempo > 0)
        std::snprintf(text, sizeof text, "MASTER %d  %.1f BPM", master,
                      view.link.decks[static_cast<std::size_t>(master - 1)].tempo);
    else
        std::snprintf(text, sizeof text, "NO MASTER");
    dl.text(r.x, y + 34, Align::Left, TextStyleId::Caption, master != 0 ? p.master : p.muted, text);
    dl.text(r.x + r.w, y + 34, Align::Right, TextStyleId::Caption, p.sync, "SYNC");
    // Performing, the selected take by its number and name
    const int sel = view.takes.selected;
    if (! view.sampling && sel >= 0 && sel < static_cast<int>(view.takes.cells.size()) && y + 58 <= r.y + r.h)
    {
        const auto& c = view.takes.cells[static_cast<std::size_t>(sel)];
        if (c.state != TakeCell::State::Empty)
        {
            std::snprintf(text, sizeof text, "TAKE %d", sel + 1);
            dl.text(r.x, y + 58, Align::Left, TextStyleId::BodyStrong, p.accent, text);
            dl.text(r.x + 80, y + 58, Align::Left, TextStyleId::Body, p.text, c.name);
        }
    }
}

// The layout selector at the right of the encoder strip: A, B, C, the one in use filled.
void layoutSelector(DrawList& dl, const HomeView& view, const UiContext& ctx)
{
    const auto& p = ctx.palette;
    for (int i = 0; i < kLayouts; ++i)
    {
        const RectF box{kLayoutBoxX, layoutBoxTop(i), kLayoutBoxSize, kLayoutBoxSize};
        const bool on = static_cast<int>(view.layout) == i;
        if (on)
            dl.fill(box, p.accent);
        else
            dl.stroke(box, p.line, static_cast<float>(tk::borderHairline));
        dl.text(box.x + box.w * 0.5f, box.y + box.h * 0.5f, Align::Centre, TextStyleId::Caption,
                on ? p.onAccent : p.muted, kLayoutNames[i]);
    }
}
} // namespace

void HomeScreen::build(DrawList& dl, const HomeView& view, const UiContext& ctx) const
{
    const auto& p = ctx.palette;
    dl.fill({0, 0, static_cast<float>(tk::canvasWidth), static_cast<float>(tk::canvasHeight)}, p.bg);

    dl.text(kLeft, kHeaderY, Align::Left, TextStyleId::Title, p.text, view.name);
    std::string version = "v";
    version += view.version;
    const float versionX = kLeft + ctx.measure(TextStyleId::Title, view.name) + tk::space[4];
    dl.text(versionX, kHeaderY, Align::Left, TextStyleId::ValueS, p.accent, version);
    dl.text(versionX + ctx.measure(TextStyleId::ValueS, version) + tk::space[4], kHeaderY, Align::Left,
            TextStyleId::Caption, p.muted, view.status);
    (void)linkStatus(dl, view.link, ctx);
    const float meterW = systemMeter(nullptr, view.system, 0, ctx);
    (void)systemMeter(&dl, view.system, kRight - meterW, ctx);
    // The mode, left of the system meter: REC on red while SAMPLING, else PERFORM, in a box that fits either
    {
        const char* mode = view.sampling ? "REC" : "PERFORM";
        const float w =
            std::max(ctx.measure(TextStyleId::BodyStrong, "REC"), ctx.measure(TextStyleId::BodyStrong, "PERFORM")) +
            2 * tk::space[2];
        const float x = kRight - meterW - tk::space[5] - w;
        if (view.sampling)
            dl.fill({x, kHeaderY - 11, w, 22}, p.danger);
        else
            dl.stroke({x, kHeaderY - 11, w, 22}, p.line, static_cast<float>(tk::borderHairline));
        dl.text(x + w / 2, kHeaderY, Align::Centre, TextStyleId::BodyStrong, view.sampling ? p.text : p.muted, mode);
        // PHONES between the cue and MAIN, as the strip left it: a marker on a short track, CUE left, MAIN right
        constexpr float kTrack = 36;
        const float mainW = ctx.measure(TextStyleId::Caption, "MAIN");
        const float right = x - tk::space[4], trackX = right - mainW - tk::space[2] - kTrack;
        dl.text(right, kHeaderY, Align::Right, TextStyleId::Caption, p.muted, "MAIN");
        dl.fill({trackX, kHeaderY - 1, kTrack, 2}, p.line);
        const float at = trackX + kTrack * (1.0f - std::clamp(view.phonesMix, 0.0f, 1.0f));
        dl.fill({at - 1, kHeaderY - 5, 3, 10}, p.cue);
        dl.text(trackX - tk::space[2], kHeaderY, Align::Right, TextStyleId::Caption, p.muted, "CUE");
    }
    dl.fill({kLeft, kHeaderRuleY, kRight - kLeft, static_cast<float>(tk::borderHairline)}, p.line);

    switch (view.layout)
    {
    case Layout::Timeline:
        decks(dl, view, ctx);
        titleRow(dl, view, ctx, kBelowTiles + 5);
        meters(dl, view, p);
        timeline(dl, view, ctx, {kTimelineBox.x, kTimelineBox.y, kTimelineBox.w, kTimelineBox.h});
        transportBox(dl, view, ctx, {kTakesLeft, kBelowTiles + 20, kRight - kTakesLeft, kCaptionY - kBelowTiles - 36});
        takes(dl, view.takes, ctx);
        break;
    case Layout::Lanes:
        titleRow(dl, view, ctx, kLanesTop + 10);
        meters(dl, view, p);
        lanes(dl, view, ctx);
        transportBox(dl, view, ctx, {kTakesLeft, kLanesTop + 26, kRight - kTakesLeft, kCaptionY - kLanesTop - 42});
        takes(dl, view.takes, ctx);
        break;
    case Layout::Pads:
        decks(dl, view, ctx);
        titleRow(dl, view, ctx, kBelowTiles + 5);
        meters(dl, view, p);
        barStrip(dl, view, ctx, {kContentLeft, kBelowTiles + 18, kRight - kContentLeft, 36});
        bigPads(dl, view, ctx, {kBigPadsBox.x, kBigPadsBox.y, kBigPadsBox.w, kBigPadsBox.h});
        break;
    }

    dl.fill({kLeft, kFooterRuleY, kRight - kLeft, static_cast<float>(tk::borderHairline)}, p.line);
    encoders(dl, view, ctx);
    layoutSelector(dl, view, ctx);
}
} // namespace gui::home
