#include "gui/screens/home/HomeScreen.h"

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
constexpr float kLinkY = 14, kMetersY = 40; // the header's right corner: rephrase on the link, the system meter
constexpr float kFooterRuleY = 438, kEncNameY = 450, kEncValueY = 467;

// The decks as Deckbench shows them, 1 to 4, then rephrase's own tile.
constexpr float kTileTop = 60, kTileH = 76, kTileGap = 8, kTilePad = 6, kNumSize = 26;
constexpr float kTileW = (kRight - kLeft - 4 * kTileGap) / 5;
float tileX(int i) { return std::round(kLeft + static_cast<float>(i) * (kTileW + kTileGap)); }
// The input deck's title, with a message for the DJ at its right, then the timeline: the input's waveform over the
// bars, and the takes' clips on rows under it.
constexpr float kTitleY = 151;
constexpr float kTimeTop = 166, kTimeWaveH = 46, kClipTop = kTimeTop + kTimeWaveH + 2, kClipH = 10, kClipGap = 1;
constexpr float kTimeBottom = kClipTop + kTimelineRows * (kClipH + kClipGap) - kClipGap;

// The encoder strip at the bottom, one to a knob's width from the margin: the six knobs sit evenly under the screen.
float knobX(int knob) { return kLeft + std::round(800.0f * static_cast<float>(knob - 1) / 6.0f); }

// LINE IN: one lane of waveform mirrored on its centre line, L above and R below, and one vertical meter beside it
// with L and R side by side and flush inside it, its scale at its right.
constexpr float kRuleY = 252, kCaptionY = 272;
constexpr float kLaneTop = 292, kLaneH = 122;
constexpr float kColumnW = 1;   // one pixel of the screen
constexpr int kWaveShown = 250; // the last 2.5 s
constexpr float kWaveLeft = kLeft + 30, kWaveRight = kWaveLeft + kColumnW * kWaveShown;
constexpr float kBarLeft = kWaveRight + 20, kSideW = 7, kBarRight = kBarLeft + 2 * kSideW; // L then R
constexpr float kBarTop = kLaneTop, kBarBottom = kLaneTop + kLaneH;
constexpr float kReadoutRight = 515;

// The takes: the pads as they lie, pad 1 at the bottom left.
constexpr float kTakesLeft = 540, kTakesTop = 288, kCellGap = 4;
constexpr float kCellW = (kRight - kTakesLeft - 3 * kCellGap) / 4, kCellH = 32;

// The meter's range, and where amber and red start.
constexpr float kFloorDb = -60, kWarnDb = -6, kClipDb = -1;
constexpr float kClipLinear = 0.891f; // -1 dBFS
constexpr float kScaleMarks[] = {-60, -48, -36, -24, -12, 0};

float yOf(float db)
{
    const float t = std::clamp((db - kFloorDb) / -kFloorDb, 0.0f, 1.0f);
    return kBarBottom - t * (kBarBottom - kBarTop);
}

std::uint32_t zoneColour(const tk::Palette& p, float db)
{
    return db >= kClipDb ? p.danger : db >= kWarnDb ? p.warn : p.text;
}

// One side's column of the meter, from the bottom: white up to -6 dB, amber up to -1 dB, red above, and its peak.
void column(DrawList& dl, const tk::Palette& p, float x, const Level& level)
{
    if (level.db > kFloorDb)
    {
        const float y = yOf(level.db), yWarn = yOf(kWarnDb), yClip = yOf(kClipDb);
        const float white = std::max(y, yWarn);
        dl.fill({x, white, kSideW, kBarBottom - white}, p.text);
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
        const float y = std::max(yOf(level.peakDb), kBarTop);
        dl.fill({x, y, kSideW, static_cast<float>(tk::borderFocus)}, zoneColour(p, level.peakDb));
    }
}

// The meter: one vertical bar, L and R side by side and flush inside it.
void bar(DrawList& dl, const tk::Palette& p, const std::array<Level, 2>& levels)
{
    dl.fill({kBarLeft, kBarTop, kBarRight - kBarLeft, kBarBottom - kBarTop}, p.unlit);
    column(dl, p, kBarLeft, levels[0]);
    column(dl, p, kBarLeft + kSideW, levels[1]);
}

void readout(DrawList& dl, const tk::Palette& p, float centreY, float db)
{
    char text[16];
    if (db <= kFloorDb)
        std::snprintf(text, sizeof text, "-inf");
    else
        std::snprintf(text, sizeof text, "%.1f", static_cast<double>(db));
    dl.text(kReadoutRight, centreY, Align::Right, TextStyleId::ValueS, db >= kWarnDb ? zoneColour(p, db) : p.text, text);
}

// The last 2.5 seconds, oldest on the left, mirrored on the centre line: each column of one pixel rises with L's
// loudest sample and falls with R's, so silence is a line. Red where a side reaches -1 dBFS.
void lane(DrawList& dl, const tk::Palette& p, const Wave& wave)
{
    dl.fill({kWaveLeft, kLaneTop, kWaveRight - kWaveLeft, kLaneH}, p.unlit);
    const float mid = kLaneTop + kLaneH * 0.5f, half = kLaneH * 0.5f;
    for (int i = 0; i < kWaveShown; ++i)
    {
        const auto at = static_cast<std::size_t>((wave.next + kWaveColumns - kWaveShown + i) % kWaveColumns);
        float peak[2];
        for (std::size_t ch = 0; ch < 2; ++ch)
        {
            const auto& c = wave.columns[ch][at];
            peak[ch] = std::min(1.0f, std::max(std::fabs(c.hi), std::fabs(c.lo)));
        }
        const float x = kWaveLeft + static_cast<float>(i) * kColumnW;
        const float up = std::max(peak[0] * half, kColumnW * 0.5f), down = std::max(peak[1] * half, kColumnW * 0.5f);
        dl.fill({x, mid - up, kColumnW, up}, peak[0] >= kClipLinear ? p.danger : p.text);
        dl.fill({x, mid, kColumnW, down}, peak[1] >= kClipLinear ? p.danger : p.text);
    }
}

// The system meter in the header's corner: small bars, each with a short label. The bar is grey and its line white
// while all is well, amber then red when high. CPU: all cores, the line the busiest. DSP: the average share of each
// audio period, the line the worst period of the last second. RAM: in use, the line the most since start. FRAME: a
// frame's drawing time against 16.7 ms, the line the slowest of the last second. Then the frame rate and the xruns.
// Without a draw list it only measures.
constexpr float kMeterW = 26, kMeterH = 8;

void meter(DrawList* dl, const tk::Palette& p, float& x, const UiContext& ctx, const char* label, float bar,
           float line, float amber, float red)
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


// rephrase's own place on the link, at the right of the header. Returns where its text starts.
float linkStatus(DrawList& dl, const LinkView& link, const UiContext& ctx)
{
    const auto& p = ctx.palette;
    using Phase = LinkView::Phase;
    char text[96];
    switch (link.phase)
    {
    case Phase::Off: std::snprintf(text, sizeof text, "PRO DJ LINK OFF"); break;
    case Phase::NoNetwork: std::snprintf(text, sizeof text, "PRO DJ LINK \xC2\xB7 NO NETWORK"); break;
    case Phase::NoCable: std::snprintf(text, sizeof text, "PRO DJ LINK \xC2\xB7 NO CABLE"); break;
    case Phase::Addressing: std::snprintf(text, sizeof text, "PRO DJ LINK \xC2\xB7 ADDRESS..."); break;
    case Phase::Listening: std::snprintf(text, sizeof text, "PRO DJ LINK \xC2\xB7 LISTENING"); break;
    case Phase::NoNumber: std::snprintf(text, sizeof text, "PRO DJ LINK \xC2\xB7 NO FREE NUMBER"); break;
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
void tileFrame(DrawList& dl, const tk::Palette& p, float x, bool input)
{
    const RectF r {x, kTileTop, kTileW, kTileH};
    if (input)
    {
        dl.fill(r, p.surface);
        dl.stroke(r, p.accent, static_cast<float>(tk::borderFocus));
    }
    else
        dl.stroke(r, p.line, static_cast<float>(tk::borderHairline));
}

void numberBox(DrawList& dl, float x, std::string_view label, std::uint32_t fill,
               std::uint32_t colour, bool filled)
{
    const RectF n {x + kTilePad, kTileTop + kTilePad, kNumSize, kNumSize};
    if (filled)
        dl.fill(n, fill);
    else
        dl.stroke(n, fill, static_cast<float>(tk::borderHairline));
    dl.text(n.x + kNumSize * 0.5f, n.y + kNumSize * 0.5f, Align::Centre, TextStyleId::Label, colour, label);
}

// A deck: its number (filled orange while it is the tempo master, white while it plays), its model, its tempo, its
// beat in the bar, MASTER or SYNC, and a green line at the bottom while it is on air. INPUT marks the deck the input
// follows, AUTO when it follows the master.
void deckTile(DrawList& dl, const UiContext& ctx, float x, int number, const LinkView::Deck& d, bool input,
              bool autoPick)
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
    if (input)
        dl.text(right, kTileTop + kTileH - 14, Align::Right, TextStyleId::Caption, p.accent, autoPick ? "AUTO" : "INPUT");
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
        const RectF q {x + kTilePad + static_cast<float>(b - 1) * (kSquare + kSquareGap), kTileTop + kTileH - 18,
                       kSquare, kSquare};
        if (d.playing && d.barBeat == b)
            dl.fill(q, b == 1 ? p.text : p.muted);
        else
            dl.stroke(q, p.line, static_cast<float>(tk::borderHairline));
    }
    if (d.onAir)
        dl.fill({x + 1, kTileTop + kTileH - 3, kTileW - 2, 3}, p.on);
}

// rephrase's own tile: its number on the link, its transport, and SYNC, which it always is.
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
    case State::Playing: dl.text(x + kTilePad, rowTwo, Align::Left, TextStyleId::Label, p.on, "PLAYING"); break;
    case State::Starting:
        dl.text(x + kTilePad, rowTwo, Align::Left, TextStyleId::Label,
                ::gui::theme::blinkOn(ctx.nowMs, tk::motionBlinkFastMs) ? p.text : p.muted, "NEXT BAR");
        break;
    case State::Stopped: dl.text(x + kTilePad, rowTwo, Align::Left, TextStyleId::Label, p.muted, "STOPPED"); break;
    }
    dl.text(x + kTileW - kTilePad, kTileTop + kTileH - 14, Align::Right, TextStyleId::Caption, p.sync, "SYNC");
}

void decks(DrawList& dl, const HomeView& view, const UiContext& ctx)
{
    const auto& link = view.link;
    for (int n = 1; n <= 4; ++n)
        deckTile(dl, ctx, tileX(n - 1), n, link.decks[static_cast<std::size_t>(n - 1)], link.followed == n,
                 link.autoPick);
    ownTile(dl, view, ctx, tileX(4));
}


void lineIn(DrawList& dl, const HomeView& view, const tk::Palette& p)
{
    dl.fill({kLeft, kRuleY, kRight - kLeft, static_cast<float>(tk::borderHairline)}, p.line);
    dl.text(kLeft, kCaptionY, Align::Left, TextStyleId::Label, p.muted, "LINE IN");
    if (! view.lineIn)
    {
        dl.text(kWaveLeft, kLaneTop + kLaneH * 0.5f, Align::Left, TextStyleId::Label, p.warn,
                "NO LINE IN: THE AUDIO INPUT DID NOT OPEN");
        return;
    }
    dl.text(kWaveRight, kCaptionY, Align::Right, TextStyleId::Caption, p.muted, "LAST 2.5 S");
    dl.text(kReadoutRight, kCaptionY, Align::Right, TextStyleId::Caption, p.muted, "DBFS");
    const float mid = kLaneTop + kLaneH * 0.5f;
    dl.text(kLeft, mid - kLaneH * 0.25f, Align::Left, TextStyleId::Label, p.muted, "L");
    dl.text(kLeft, mid + kLaneH * 0.25f, Align::Left, TextStyleId::Label, p.muted, "R");
    lane(dl, p, view.wave);
    bar(dl, p, view.lineInLevel);
    readout(dl, p, mid, std::max(view.lineInLevel[0].peakDb, view.lineInLevel[1].peakDb));
    const float tickLeft = kBarRight + tk::space[1];
    for (const float mark : kScaleMarks)
    {
        const float y = yOf(mark);
        dl.fill({tickLeft, y - 0.5f, static_cast<float>(tk::space[2]), 1}, p.lineStrong);
        char text[8];
        std::snprintf(text, sizeof text, "%d", static_cast<int>(mark));
        dl.text(tickLeft + tk::space[2] + tk::space[1], y, Align::Left, TextStyleId::Caption, p.muted, text);
    }
}
// The encoder strip: each knob's name and value over it, when it does something on the page.
void encoders(DrawList& dl, const HomeView& view, const tk::Palette& p)
{
    for (int k = 1; k <= 6; ++k)
    {
        const auto& e = view.encoders[static_cast<std::size_t>(k - 1)];
        if (e.name.empty())
            continue;
        dl.text(knobX(k), kEncNameY, Align::Left, TextStyleId::Caption, p.muted, e.name);
        dl.text(knobX(k), kEncValueY, Align::Left, TextStyleId::Label, e.dim ? p.muted : p.text, e.value);
    }
}


// What the armed or recording take does, over the pads. Else what a pad does.
void takeLine(DrawList& dl, const TakesView& t, const tk::Palette& p)
{
    using S = TakeCell::State;
    char text[64];
    dl.text(kTakesLeft, kCaptionY, Align::Left, TextStyleId::Label, p.muted, "TAKES");
    if (t.focus < 0)
    {
        dl.text(kRight, kCaptionY, Align::Right, TextStyleId::Caption, p.muted, "PAD ARMS \xC2\xB7 SHIFT: RETRO");
        return;
    }
    const auto& c = t.cells[static_cast<std::size_t>(t.focus)];
    if (c.state == S::Armed && c.waiting)
        std::snprintf(text, sizeof text, "%d \xC2\xB7 WAITING FOR BEATS", t.focus + 1);
    else if (c.state == S::Armed)
        std::snprintf(text, sizeof text, "%d \xC2\xB7 IN %.1f BEATS", t.focus + 1, static_cast<double>(c.waitBeats));
    else
        std::snprintf(text, sizeof text, "%d \xC2\xB7 REC %.1f / %d", t.focus + 1,
                      static_cast<double>(c.progress * static_cast<float>(c.beats)), c.beats);
    dl.text(kRight, kCaptionY, Align::Right, TextStyleId::Caption, p.text, text);
}

// One pad's take: its number, its length, its state, and a bar of its progress at the bottom. On air is green, in
// the headphones cyan, recording white with its progress, armed a blinking frame. A take off the deck's tempo says it.
void cell(DrawList& dl, const TakeCell& c, int pad, float x, float y, const UiContext& ctx)
{
    using S = TakeCell::State;
    const auto& p = ctx.palette;
    const RectF r {x, y, kCellW, kCellH};
    const std::uint32_t colour = c.state == S::Playing ? (c.onMain ? p.on : p.cue) : p.text;
    const bool blinkFast = ::gui::theme::blinkOn(ctx.nowMs, tk::motionBlinkFastMs);
    char text[16];
    switch (c.state)
    {
    case S::Empty: dl.stroke(r, p.line, static_cast<float>(tk::borderHairline)); break;
    case S::Armed:
        dl.stroke(r, ::gui::theme::blinkOn(ctx.nowMs, tk::motionBlinkSlowMs) ? p.text : p.line,
                  static_cast<float>(tk::borderFocus));
        break;
    case S::Recording:
        dl.fill(r, p.surface);
        dl.stroke(r, p.text, static_cast<float>(tk::borderFocus));
        dl.fill({x, y + kCellH - 4, kCellW * std::clamp(c.progress, 0.0f, 1.0f), 4}, p.text);
        break;
    case S::Playing:
        dl.fill(r, p.surface);
        // A change waiting for its line blinks in the colour it goes to.
        dl.stroke(r, c.pending && blinkFast ? (c.onMain ? p.cue : p.on) : colour, static_cast<float>(tk::borderFocus));
        dl.fill({x + kCellW * std::clamp(c.progress, 0.0f, 1.0f) - 1, y + kCellH - 4, 2, 4}, colour);
        break;
    }
    std::snprintf(text, sizeof text, "%d", pad);
    dl.text(x + tk::space[2], y + 10, Align::Left, TextStyleId::Caption, c.state == S::Empty ? p.muted : colour,
            text);
    if (c.state == S::Empty)
        return;
    if (c.beats > 0)
    {
        std::snprintf(text, sizeof text, "%d", c.beats);
        dl.text(x + kCellW - tk::space[2], y + 10, Align::Right, TextStyleId::Caption, colour, text);
    }
    if (c.tempoOff)
        dl.text(x + kCellW * 0.5f, y + 22, Align::Centre, TextStyleId::Caption, p.warn, "TEMPO");
    else if (c.state == S::Playing && c.onMain)
        dl.text(x + kCellW * 0.5f, y + 22, Align::Centre, TextStyleId::Caption, p.on, "AIR");
}

void takes(DrawList& dl, const TakesView& t, const UiContext& ctx)
{
    takeLine(dl, t, ctx.palette);
    for (int i = 0; i < 16; ++i)
    {
        const int col = i % 4, row = 3 - i / 4;
        cell(dl, t.cells[static_cast<std::size_t>(i)], i + 1, kTakesLeft + static_cast<float>(col) * (kCellW + kCellGap),
             kTakesTop + static_cast<float>(row) * (kCellH + kCellGap), ctx);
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

// The input deck and its track, as the drive it is on names it. The note for the DJ at the right.
void titleRow(DrawList& dl, const HomeView& view, const UiContext& ctx)
{
    using T = LinkView::Title;
    const auto& p = ctx.palette;
    const auto& link = view.link;
    float right = kRight;
    if (! view.note.empty())
    {
        dl.text(kRight, kTitleY, Align::Right, TextStyleId::Caption, p.warn, view.note);
        right -= ctx.measure(TextStyleId::Caption, view.note) + tk::space[5];
    }
    char text[64];
    if (link.followed == 0)
        std::snprintf(text, sizeof text, "NO INPUT DECK");
    else
        std::snprintf(text, sizeof text, "DECK %d", link.followed);
    dl.text(kLeft, kTitleY, Align::Left, TextStyleId::Caption, p.muted, text);
    const float x = kLeft + ctx.measure(TextStyleId::Caption, "DECK 0") + tk::space[4];
    if (link.followed == 0)
        return;
    if (link.titleState == T::Found)
    {
        const std::string title = fitted(ctx, TextStyleId::Label, link.title.empty() ? "UNTITLED" : link.title,
                                         (right - x) * (link.artist.empty() ? 1.0f : 0.65f));
        dl.text(x, kTitleY, Align::Left, TextStyleId::Label, p.text, title);
        if (link.artist.empty())
            return;
        const float ax = x + ctx.measure(TextStyleId::Label, title) + tk::space[4];
        dl.text(ax, kTitleY, Align::Left, TextStyleId::Label, p.muted, fitted(ctx, TextStyleId::Label, link.artist, right - ax));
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
    dl.text(x, kTitleY, Align::Left, TextStyleId::Label, p.muted, text);
}

// The timeline, as Deckbench draws a deck's strip: every other bar a little lighter, the downbeats in red and the
// beats in grey, the past dimmer, the input's waveform mirrored on its centre line, and now as a white line with a
// marker. Under it the takes, a row each: green on air, cyan in the headphones, white while cut.
void timeline(DrawList& dl, const HomeView& view, const UiContext& ctx)
{
    const auto& p = ctx.palette;
    const auto& t = view.timeline;
    const float span = t.backBeats + t.aheadBeats, perBeat = kTimelinePx / span;
    const float nowX = kLeft + static_cast<float>(t.nowPx);
    const auto xOf = [&](float beats) { return nowX + beats * perBeat; };
    dl.fill({kLeft, kTimeTop, kTimelinePx, kTimeBottom - kTimeTop}, p.unlit);

    if (t.beats)
    {
        // The bars: the first downbeat at or before the left edge, then every 4 beats.
        float bar = -t.phase - 4.0f * std::ceil((t.backBeats - t.phase) / 4.0f);
        for (; bar <= t.aheadBeats; bar += 4)
        {
            const bool lighter = static_cast<int>(std::lround((bar + t.phase) / 4.0f)) % 2 != 0;
            const float x0 = std::max(xOf(bar), kLeft), x1 = std::min(xOf(bar + 4), kRight);
            if (lighter && x1 > x0)
                dl.fill({x0, kTimeTop, x1 - x0, kTimeBottom - kTimeTop}, ::gui::theme::withOpacity(p.lineStrong, 0.18f));
            for (int k = 0; k < 4; ++k)
            {
                const float x = xOf(bar + static_cast<float>(k));
                if (x < kLeft || x > kRight - 1)
                    continue;
                const float dim = bar + static_cast<float>(k) < 0 ? 0.45f : 1.0f;
                if (k == 0)
                    dl.fill({x - 1, kTimeTop, 2, kTimeBottom - kTimeTop}, ::gui::theme::withOpacity(p.danger, dim));
                else
                    dl.fill({x, kTimeTop + kTimeWaveH * 0.5f, 1, kTimeWaveH * 0.5f}, ::gui::theme::withOpacity(p.muted, dim));
            }
        }
    }

    const float mid = kTimeTop + kTimeWaveH * 0.5f, half = kTimeWaveH * 0.5f * 0.9f;
    const std::uint32_t ink = ::gui::theme::withOpacity(p.text, 0.7f);
    for (int px = 0; px < t.nowPx; ++px)
    {
        const float h = std::max(t.past[static_cast<std::size_t>(px)] * half, 0.5f);
        dl.fill({kLeft + static_cast<float>(px), mid - h, 1, 2 * h}, ink);
    }

    using K = TimelineView::Clip::Kind;
    for (int i = 0; i < t.clipCount; ++i)
    {
        const auto& c = t.clips[static_cast<std::size_t>(i)];
        const float x0 = std::max(xOf(c.from), kLeft), x1 = std::min(xOf(c.to), kRight);
        if (x1 - x0 < 1)
            continue;
        const float y = kClipTop + static_cast<float>(c.row) * (kClipH + kClipGap);
        const std::uint32_t colour = c.kind == K::Plays || c.kind == K::Cut ? (c.onMain ? p.on : p.cue) : p.text;
        switch (c.kind)
        {
        case K::Cut: // where it was cut: its outline, over the waveform it came from
            dl.stroke({x0, y, x1 - x0, kClipH}, ::gui::theme::withOpacity(colour, 0.7f), 1);
            dl.fill({x0, kTimeTop, x1 - x0, kTimeWaveH}, ::gui::theme::withOpacity(colour, 0.12f));
            break;
        case K::Recording: dl.fill({x0, y, x1 - x0, kClipH}, p.text); break;
        case K::Coming: dl.stroke({x0, y, x1 - x0, kClipH}, p.text, 1); break;
        case K::Plays:
        {
            const float alpha = c.silent ? 0.35f : 1.0f;
            dl.fill({x0, y, x1 - x0, kClipH}, ::gui::theme::withOpacity(colour, 0.22f * alpha));
            // Its waveform: each pixel the part of the round it plays there, and a mark where each round starts
            const auto* overview = &view.takes.cells[static_cast<std::size_t>(c.pad - 1)].overview;
            const float round = std::max(c.roundBeats, 0.25f);
            for (float x = x0; x < x1; x += 1)
            {
                float at = std::fmod(((x - nowX) / perBeat - c.roundStart) / round, 1.0f);
                if (at < 0)
                    at += 1;
                const auto k = std::min(static_cast<std::size_t>(at * TakeCell::kOverview),
                                        static_cast<std::size_t>(TakeCell::kOverview - 1));
                const float h = std::max((*overview)[k] * (kClipH * 0.5f - 1), 0.5f);
                dl.fill({x, y + kClipH * 0.5f - h, 1, 2 * h}, ::gui::theme::withOpacity(colour, alpha));
            }
            for (float b = c.roundStart; xOf(b) < x1; b += round)
                if (xOf(b) >= x0)
                    dl.fill({xOf(b), y, 1, kClipH}, ::gui::theme::withOpacity(colour, alpha));
            break;
        }
        }
    }

    dl.fill({nowX - 1, kTimeTop, 2, kTimeBottom - kTimeTop}, p.text);
    dl.fill({nowX - 4, kTimeTop, 8, 3}, p.text);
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
    (void) linkStatus(dl, view.link, ctx);
    const float meterW = systemMeter(nullptr, view.system, 0, ctx);
    (void) systemMeter(&dl, view.system, kRight - meterW, ctx);
    dl.fill({kLeft, kHeaderRuleY, kRight - kLeft, static_cast<float>(tk::borderHairline)}, p.line);

    decks(dl, view, ctx);
    titleRow(dl, view, ctx);
    timeline(dl, view, ctx);
    lineIn(dl, view, p);
    takes(dl, view.takes, ctx);

    dl.fill({kLeft, kFooterRuleY, kRight - kLeft, static_cast<float>(tk::borderHairline)}, p.line);
    encoders(dl, view, p);
}
} // namespace gui::home
