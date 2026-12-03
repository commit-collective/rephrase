#include "gui/screens/home/HomeScreen.h"

#include "gui/theme/Theme.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace gui::home
{
namespace
{
namespace tk = ::gui::tokens;

// The layout on the 800 x 480 lpx canvas, one lpx a pixel of the screen. Edges sit on whole pixels.
constexpr float kLeft = 40, kRight = 760;
constexpr float kHeaderY = 30, kHeaderRuleY = 52;
constexpr float kFooterRuleY = 438, kFooterY = 456;

// Pro DJ Link: a chip for AUTO and each player, then the followed player in three columns: its tempo, its beat in
// the bar and its place, and what it is doing.
constexpr float kChipTop = 64, kChipH = 26, kChipW = 35, kAutoW = 55, kChipGap = 5;
constexpr float kChipsLeft = kLeft + 70;
constexpr float kDeckY = 110, kTempoY = 148, kPitchY = 182, kPlaceY = 182, kLoopY = 212;
constexpr float kBeatsLeft = 300, kBeatSize = 28, kBeatGap = 6, kBeatsTop = 134;
constexpr float kBadgeW = 88, kBadgeH = 22, kBadgeGap = 5, kBadgesTop = 122;
constexpr float kBadgesLeft = kRight - 3 * kBadgeW - 2 * kBadgeGap;

// The knobs' settings, one to a knob's width from the margin: the six knobs sit evenly under the screen.
constexpr float kKnobsY = 232;
float knobX(int knob) { return kLeft + std::round(800.0f * static_cast<float>(knob - 1) / 6.0f); }

// LINE IN: one lane of waveform mirrored on its centre line, L above and R below, and one meter beside it with L and R
// flush inside it, its scale under it.
constexpr float kRuleY = 252, kCaptionY = 272;
constexpr float kLaneTop = 292, kLaneH = 122;
constexpr float kColumnW = 1;   // one pixel of the screen
constexpr int kWaveShown = 250; // the last 2.5 s
constexpr float kWaveLeft = kLeft + 30, kWaveRight = kWaveLeft + kColumnW * kWaveShown;
constexpr float kBarLeft = kWaveRight + 20, kBarRight = 465, kBarH = 24; // both sides, half each
constexpr float kReadoutRight = 515;

// The takes: the pads as they lie, pad 1 at the bottom left.
constexpr float kTakesLeft = 540, kTakesTop = 288, kCellGap = 4;
constexpr float kCellW = (kRight - kTakesLeft - 3 * kCellGap) / 4, kCellH = 32;
constexpr float kScaleY = kLaneTop + kLaneH * 0.5f + kBarH * 0.5f + 16;

// The meter's range, and where amber and red start.
constexpr float kFloorDb = -60, kWarnDb = -6, kClipDb = -1;
constexpr float kClipLinear = 0.891f; // -1 dBFS
constexpr float kScaleMarks[] = {-60, -48, -36, -24, -12, 0};

float xOf(float db)
{
    const float t = std::clamp((db - kFloorDb) / -kFloorDb, 0.0f, 1.0f);
    return kBarLeft + t * (kBarRight - kBarLeft);
}

std::uint32_t zoneColour(const tk::Palette& p, float db)
{
    return db >= kClipDb ? p.danger : db >= kWarnDb ? p.warn : p.text;
}

// One side's half of the meter, `h` high from `top`.
void barHalf(DrawList& dl, const tk::Palette& p, float top, float h, const Level& level)
{
    if (level.db > kFloorDb)
    {
        // White up to -6 dB, amber up to -1 dB, red above.
        const float x = xOf(level.db), xWarn = xOf(kWarnDb), xClip = xOf(kClipDb);
        dl.fill({kBarLeft, top, std::min(x, xWarn) - kBarLeft, h}, p.text);
        if (x > xWarn)
            dl.fill({xWarn, top, std::min(x, xClip) - xWarn, h}, p.warn);
        if (x > xClip)
            dl.fill({xClip, top, x - xClip, h}, p.danger);
    }
    if (level.peakDb > kFloorDb)
    {
        const float x = std::min(xOf(level.peakDb), kBarRight - tk::borderFocus);
        dl.fill({x, top, static_cast<float>(tk::borderFocus), h}, zoneColour(p, level.peakDb));
    }
}

// The meter: one bar, L in its upper half and R in its lower half, flush.
void bar(DrawList& dl, const tk::Palette& p, float top, const std::array<Level, 2>& levels)
{
    dl.fill({kBarLeft, top, kBarRight - kBarLeft, kBarH}, p.unlit);
    barHalf(dl, p, top, kBarH * 0.5f, levels[0]);
    barHalf(dl, p, top + kBarH * 0.5f, kBarH * 0.5f, levels[1]);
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

// The system meter in the footer: small bars like LINE IN's, each with a short label. The bar is grey and its line
// white while all is well, amber then red when high. CPU: all cores, the line the busiest. DSP: the average share of
// each audio period, the line the worst period of the last second. RAM: in use, the line the most since start.
// FRAME: a frame's drawing time against 16.7 ms, the line the slowest of the last second, then the frame rate.
constexpr float kMeterW = 44, kMeterH = 8;

void meter(DrawList& dl, const tk::Palette& p, float& x, const UiContext& ctx, const char* label, float bar, float line,
           float amber, float red)
{
    const auto level = [&](float v, std::uint32_t fine) { return v >= red ? p.danger : v >= amber ? p.warn : fine; };
    dl.text(x, kFooterY, Align::Left, TextStyleId::Caption, p.muted, label);
    x += ctx.measure(TextStyleId::Caption, label) + tk::space[2];
    const float top = kFooterY - kMeterH * 0.5f;
    dl.fill({x, top, kMeterW, kMeterH}, p.unlit);
    dl.fill({x, top, kMeterW * std::clamp(bar, 0.0f, 1.0f), kMeterH}, level(bar, p.muted));
    const float at = std::min(x + kMeterW * std::clamp(line, 0.0f, 1.0f), x + kMeterW - 2);
    dl.fill({at, top - 2, 2, kMeterH + 4}, level(line, p.text));
    x += kMeterW + tk::space[4];
}

void systemMeter(DrawList& dl, const SystemView& s, float x, const UiContext& ctx)
{
    const auto& p = ctx.palette;
    meter(dl, p, x, ctx, "CPU", s.cpu, s.busiestCore, 0.75f, 0.9f);
    meter(dl, p, x, ctx, "DSP", s.dsp, s.dspPeak, 0.6f, 0.85f);
    const float total = s.ramTotalMb > 0 ? s.ramTotalMb : 1;
    meter(dl, p, x, ctx, "RAM", s.ramUsedMb / total, s.ramPeakMb / total, 0.8f, 0.9f);
    constexpr float kFrameMs = 1000.0f / 60.0f;
    x -= tk::space[4] - tk::space[2];
    meter(dl, p, x, ctx, "FRAME", s.frameMs / kFrameMs, s.frameMaxMs / kFrameMs, 0.75f, 1.0f);
    x -= tk::space[4] - tk::space[2];
    char text[24];
    std::snprintf(text, sizeof text, "%.0f FPS", static_cast<double>(s.fps));
    dl.text(x, kFooterY, Align::Left, TextStyleId::Caption, s.fps > 0 && s.fps < 55 ? p.warn : p.muted, text);
    x += ctx.measure(TextStyleId::Caption, "00 FPS") + tk::space[4];
    std::snprintf(text, sizeof text, "XRUN %llu", static_cast<unsigned long long>(s.xruns));
    dl.text(x, kFooterY, Align::Left, TextStyleId::Caption, s.xrunLately ? p.warn : p.muted, text);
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
    dl.text(kRight, kHeaderY, Align::Right, TextStyleId::Caption, warn ? p.warn : p.muted, text);
    return kRight - ctx.measure(TextStyleId::Caption, text);
}

void chip(DrawList& dl, const tk::Palette& p, float x, float w, std::string_view label, std::uint32_t colour,
          bool picked, bool onAir)
{
    const RectF r {x, kChipTop, w, kChipH};
    if (picked)
    {
        dl.fill(r, p.surface);
        dl.stroke(r, p.accent, static_cast<float>(tk::borderFocus));
    }
    else
        dl.stroke(r, p.line, static_cast<float>(tk::borderHairline));
    if (onAir)
        dl.fill({x + tk::space[2], kChipTop + kChipH - tk::space[2], w - 2 * tk::space[2], 2}, p.on);
    dl.text(x + w * 0.5f, kChipTop + kChipH * 0.5f, Align::Centre, TextStyleId::Label, colour, label);
}

// AUTO and the players on the link. The picked one is framed in violet. A player's number is orange while it is the
// tempo master, white while it plays, and a green line under it says it is on air.
void chips(DrawList& dl, const LinkView& link, const tk::Palette& p)
{
    dl.text(kLeft, kChipTop + kChipH * 0.5f, Align::Left, TextStyleId::Label, p.muted, "FOLLOW");
    chip(dl, p, kChipsLeft, kAutoW, "AUTO", link.autoPick ? p.text : p.muted, link.autoPick, false);
    float x = kChipsLeft + kAutoW + kChipGap;
    for (int i = 0; i < link.playerCount; ++i)
    {
        const auto& c = link.players[static_cast<std::size_t>(i)];
        char label[4];
        std::snprintf(label, sizeof label, "%d", c.number);
        const auto colour = c.master ? p.master : c.playing ? p.text : p.muted;
        chip(dl, p, x, kChipW, label, colour, ! link.autoPick && c.number == link.followed, c.onAir);
        x += kChipW + kChipGap;
    }
    dl.text(kRight, kChipTop + kChipH * 0.5f, Align::Right, TextStyleId::Caption, p.muted, "TURN SELECT TO PICK");
}

void badge(DrawList& dl, const tk::Palette& p, float x, float y, float w, std::string_view label, bool lit,
           std::uint32_t colour)
{
    dl.stroke({x, y, w, kBadgeH}, lit ? colour : p.line, static_cast<float>(tk::borderHairline));
    dl.text(x + w * 0.5f, y + kBadgeH * 0.5f, Align::Centre, TextStyleId::Label, lit ? colour : p.muted, label);
}

// The followed player: who it is, its tempo and pitch, its beat in the bar and its place in the track, and what it
// is doing. Or why there is none.
void followed(DrawList& dl, const LinkView& link, const UiContext& ctx)
{
    using Phase = LinkView::Phase;
    const auto& p = ctx.palette;
    const char* why = nullptr;
    char text[96];
    if (link.phase == Phase::Off)
        why = "PRO DJ LINK IS OFF";
    else if (link.phase == Phase::NoNetwork)
        why = "NO NETWORK: WAITING FOR AN ADDRESS";
    else if (link.phase == Phase::NoCable)
        why = "NO CABLE IN THE LINK PORT";
    else if (link.phase == Phase::Addressing)
        why = "GETTING AN ADDRESS ON THE LINK PORT";
    else if (link.followed == 0)
        why = link.playerCount == 0 ? "NO PLAYER ON THE LINK" : "AUTO FOLLOWS THE TEMPO MASTER: THERE IS NONE";
    else if (! link.present)
    {
        std::snprintf(text, sizeof text, "PLAYER %d IS NOT ON THE LINK", link.followed);
        why = text;
    }
    if (why != nullptr)
    {
        dl.text(kLeft, kTempoY, Align::Left, TextStyleId::Label, p.muted, why);
        return;
    }

    std::snprintf(text, sizeof text, "%sPLAYER %d \xC2\xB7 %s", link.autoPick ? "AUTO \xC2\xB7 " : "", link.followed,
                  link.model[0] != 0 ? link.model.data() : "?");
    dl.text(kLeft, kDeckY, Align::Left, TextStyleId::Label, p.muted, text);
    if (! link.hasStatus)
    {
        dl.text(kLeft, kTempoY, Align::Left, TextStyleId::Label, p.muted, "WAITING FOR ITS STATUS");
        return;
    }

    // Tempo and pitch.
    if (link.tempo > 0)
        std::snprintf(text, sizeof text, "%.2f", link.tempo);
    else
        std::snprintf(text, sizeof text, "--.--");
    dl.text(kLeft, kTempoY, Align::Left, TextStyleId::ValueL, link.hasTrack ? p.text : p.muted, text);
    const float bpmX = kLeft + ctx.measure(TextStyleId::ValueL, text) + tk::space[3];
    dl.text(bpmX, kTempoY + tk::space[2], Align::Left, TextStyleId::Caption, p.muted,
            link.hasTrack ? "BPM" : "BPM \xC2\xB7 NO TRACK");
    std::snprintf(text, sizeof text, "%+.2f %%", link.pitch);
    dl.text(kLeft, kPitchY, Align::Left, TextStyleId::ValueS, p.muted, text);

    // The beat in the bar: beat 1 white, the others grey, only a frame while it is paused.
    for (int b = 1; b <= 4; ++b)
    {
        const float x = kBeatsLeft + static_cast<float>(b - 1) * (kBeatSize + kBeatGap);
        const RectF r {x, kBeatsTop, kBeatSize, kBeatSize};
        const bool lit = b == link.barBeat;
        if (lit && ! link.playing)
        {
            dl.fill(r, p.unlit);
            dl.stroke(r, b == 1 ? p.text : p.lineStrong, static_cast<float>(tk::borderFocus));
        }
        else
            dl.fill(r, ! lit ? p.unlit : b == 1 ? p.text : p.muted);
    }
    // Its place: the bar and beat in the bar, and the beat in the track.
    if (link.beat != 0 && link.barBeat != 0 && link.beat >= static_cast<std::uint32_t>(link.barBeat))
    {
        const std::uint32_t bar = (link.beat - static_cast<std::uint32_t>(link.barBeat)) / 4 + 1;
        std::snprintf(text, sizeof text, "BAR %u.%d  BEAT %u", bar, link.barBeat, link.beat);
    }
    else if (link.beat != 0)
        std::snprintf(text, sizeof text, "BEAT %u", link.beat);
    else
        std::snprintf(text, sizeof text, "NO BEAT");
    dl.text(kBeatsLeft, kPlaceY, Align::Left, TextStyleId::ValueS, link.beat != 0 ? p.text : p.muted, text);

    // What it is doing.
    const float col[] = {kBadgesLeft, kBadgesLeft + kBadgeW + kBadgeGap, kBadgesLeft + 2 * (kBadgeW + kBadgeGap)};
    const float row2 = kBadgesTop + kBadgeH + kBadgeGap;
    badge(dl, p, col[0], kBadgesTop, kBadgeW, link.playing ? "PLAYING" : "PAUSED", link.playing, p.on);
    badge(dl, p, col[1], kBadgesTop, kBadgeW, "ON AIR", link.onAir, p.on);
    badge(dl, p, col[2], kBadgesTop, kBadgeW, "MASTER", link.master, p.master);
    badge(dl, p, col[0], row2, kBadgeW, "SYNC", link.sync, p.sync);
    if (link.looping && link.loopBeats != 0)
        std::snprintf(text, sizeof text, "LOOP %u BEAT%s", link.loopBeats, link.loopBeats == 1 ? "" : "S");
    else
        std::snprintf(text, sizeof text, "LOOP");
    badge(dl, p, col[1], row2, 2 * kBadgeW + kBadgeGap, text, link.looping, p.text);
    if (link.looping && link.loopFirst != 0)
    {
        std::snprintf(text, sizeof text, "BEATS %u TO %u", link.loopFirst, link.loopFirst + link.loopBeats - 1);
        dl.text(col[1], kLoopY, Align::Left, TextStyleId::Caption, p.muted, text);
    }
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
    bar(dl, p, mid - kBarH * 0.5f, view.lineInLevel);
    readout(dl, p, mid, std::max(view.lineInLevel[0].peakDb, view.lineInLevel[1].peakDb));
    const float tickTop = mid + kBarH * 0.5f + tk::space[1];
    for (const float mark : kScaleMarks)
    {
        const float x = xOf(mark);
        dl.fill({x - 0.5f, tickTop, 1, static_cast<float>(tk::space[2])}, p.lineStrong);
        char text[8];
        std::snprintf(text, sizeof text, "%d", static_cast<int>(mark));
        dl.text(x, kScaleY, Align::Centre, TextStyleId::Caption, p.muted, text);
    }
}
const char* beatsName(int beats)
{
    switch (beats)
    {
    case 1: return "1 BEAT";
    case 2: return "2 BEATS";
    case 4: return "1 BAR";
    case 8: return "2 BARS";
    case 16: return "4 BARS";
    case 32: return "8 BARS";
    }
    return "?";
}

// The knobs' settings over their knobs: the take's length (the deck's loop when it has one), the grid, the offset.
void knobs(DrawList& dl, const TakesView& t, const tk::Palette& p)
{
    char text[48];
    const auto setting = [&](int knob, const char* name, const char* value, std::uint32_t colour)
    {
        std::snprintf(text, sizeof text, "%s %s", name, value);
        dl.text(knobX(knob), kKnobsY, Align::Left, TextStyleId::Caption, colour, text);
    };
    if (t.loopBeats != 0)
    {
        char loop[24];
        std::snprintf(loop, sizeof loop, "LOOP %d", t.loopBeats);
        setting(1, "LENGTH", loop, p.text);
    }
    else
        setting(1, "LENGTH", beatsName(t.lengthBeats), p.text);
    setting(2, "GRID", beatsName(t.gridBeats), p.text);
    char offset[16];
    std::snprintf(offset, sizeof offset, "%+d MS", t.offsetMs);
    setting(3, "OFFSET", offset, t.offsetMs != 0 ? p.text : p.muted);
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
    const float linkX = linkStatus(dl, view.link, ctx);
    // A message for the DJ, between the version and the link.
    if (! view.note.empty())
        dl.text(std::round((versionX + ctx.measure(TextStyleId::ValueS, version) + linkX) * 0.5f), kHeaderY,
                Align::Centre, TextStyleId::Caption, p.warn, view.note);
    dl.fill({kLeft, kHeaderRuleY, kRight - kLeft, static_cast<float>(tk::borderHairline)}, p.line);

    chips(dl, view.link, p);
    followed(dl, view.link, ctx);
    knobs(dl, view.takes, p);
    lineIn(dl, view, p);
    takes(dl, view.takes, ctx);

    dl.fill({kLeft, kFooterRuleY, kRight - kLeft, static_cast<float>(tk::borderHairline)}, p.line);
    dl.text(kLeft, kFooterY, Align::Left, TextStyleId::Caption, p.muted, view.status);
    systemMeter(dl, view.system, kLeft + ctx.measure(TextStyleId::Caption, view.status) + tk::space[6], ctx);
    dl.text(kRight, kFooterY, Align::Right, TextStyleId::Caption, p.muted, "SHIFT+BACK QUITS");
}
} // namespace gui::home
