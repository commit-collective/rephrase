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

// The layout on the 1280 x 768 lpx canvas.
constexpr float kLeft = 64, kRight = 1216;
constexpr float kHeaderY = 48, kHeaderRuleY = 84;
constexpr float kFooterRuleY = 700, kFooterY = 730;

// Pro DJ Link: a chip for AUTO and each player, then the followed player in three columns: its tempo, its beat in
// the bar and its place, and what it is doing.
constexpr float kChipTop = 104, kChipH = 40, kChipW = 56, kAutoW = 88, kChipGap = 8;
constexpr float kChipsLeft = kLeft + 112;
constexpr float kDeckY = 176, kTempoY = 236, kPitchY = 292, kPlaceY = 292, kLoopY = 340;
constexpr float kBeatsLeft = 480, kBeatSize = 44, kBeatGap = 10, kBeatsTop = 214;
constexpr float kBadgesLeft = 780, kBadgeW = 140, kBadgeH = 36, kBadgeGap = 8, kBadgesTop = 196;

// LINE IN: a lane of waveform for each side, its meter beside it, the meter's scale under the right one.
constexpr float kRuleY = 404, kCaptionY = 436;
constexpr float kLaneTop = 468, kLaneH = 88, kLaneGap = 16;
constexpr float kColumnW = 1.6f; // one pixel of the 800 x 480 screen
constexpr float kWaveLeft = kLeft + 48, kWaveRight = kWaveLeft + kColumnW * kWaveColumns;
constexpr float kBarLeft = kWaveRight + 48, kBarRight = kRight - 136, kBarH = 28;
constexpr float kScaleY = kLaneTop + kLaneH + kLaneGap + kLaneH * 0.5f + kBarH * 0.5f + 26;

// The meter's range, and where amber and red start.
constexpr float kFloorDb = -60, kWarnDb = -6, kClipDb = -1;
constexpr float kClipLinear = 0.891f; // -1 dBFS
constexpr float kScaleMarks[] = {-60, -48, -36, -24, -12, 0};

float laneTop(int ch) { return kLaneTop + static_cast<float>(ch) * (kLaneH + kLaneGap); }

float xOf(float db)
{
    const float t = std::clamp((db - kFloorDb) / -kFloorDb, 0.0f, 1.0f);
    return kBarLeft + t * (kBarRight - kBarLeft);
}

std::uint32_t zoneColour(const tk::Palette& p, float db)
{
    return db >= kClipDb ? p.danger : db >= kWarnDb ? p.warn : p.text;
}

void bar(DrawList& dl, const tk::Palette& p, float top, const Level& level)
{
    dl.fill({kBarLeft, top, kBarRight - kBarLeft, kBarH}, p.unlit);
    if (level.db > kFloorDb)
    {
        // White up to -6 dB, amber up to -1 dB, red above.
        const float x = xOf(level.db), xWarn = xOf(kWarnDb), xClip = xOf(kClipDb);
        dl.fill({kBarLeft, top, std::min(x, xWarn) - kBarLeft, kBarH}, p.text);
        if (x > xWarn)
            dl.fill({xWarn, top, std::min(x, xClip) - xWarn, kBarH}, p.warn);
        if (x > xClip)
            dl.fill({xClip, top, x - xClip, kBarH}, p.danger);
    }
    if (level.peakDb > kFloorDb)
    {
        const float x = std::min(xOf(level.peakDb), kBarRight - tk::borderFocus);
        dl.fill({x, top, static_cast<float>(tk::borderFocus), kBarH}, zoneColour(p, level.peakDb));
    }
}

void readout(DrawList& dl, const tk::Palette& p, float centreY, float db)
{
    char text[16];
    if (db <= kFloorDb)
        std::snprintf(text, sizeof text, "-inf");
    else
        std::snprintf(text, sizeof text, "%.1f", static_cast<double>(db));
    dl.text(kRight, centreY, Align::Right, TextStyleId::ValueS, db >= kWarnDb ? zoneColour(p, db) : p.text, text);
}

// One side's last 4 seconds, oldest on the left: a column of one pixel from the lowest sample to the highest, at
// least a pixel high, so silence is a line. Red where it reaches -1 dBFS.
void lane(DrawList& dl, const tk::Palette& p, float top, const Wave& wave, int ch)
{
    dl.fill({kWaveLeft, top, kWaveRight - kWaveLeft, kLaneH}, p.unlit);
    const float mid = top + kLaneH * 0.5f, half = kLaneH * 0.5f;
    const auto& columns = wave.columns[static_cast<std::size_t>(ch)];
    for (int i = 0; i < kWaveColumns; ++i)
    {
        const auto& c = columns[static_cast<std::size_t>((wave.next + i) % kWaveColumns)];
        const float hi = std::clamp(c.hi, -1.0f, 1.0f), lo = std::clamp(c.lo, -1.0f, 1.0f);
        float y0 = mid - std::max(hi, lo) * half, y1 = mid - lo * half;
        if (y1 - y0 < kColumnW)
        {
            const float centre = (y0 + y1) * 0.5f;
            y0 = centre - kColumnW * 0.5f;
            y1 = centre + kColumnW * 0.5f;
        }
        const bool clip = std::max(hi, -lo) >= kClipLinear;
        dl.fill({kWaveLeft + static_cast<float>(i) * kColumnW, y0, kColumnW, y1 - y0}, clip ? p.danger : p.text);
    }
}

// rephrase's own place on the link, at the right of the header.
void linkStatus(DrawList& dl, const LinkView& link, const tk::Palette& p)
{
    using Phase = LinkView::Phase;
    char text[96];
    switch (link.phase)
    {
    case Phase::Off: std::snprintf(text, sizeof text, "PRO DJ LINK OFF"); break;
    case Phase::NoNetwork: std::snprintf(text, sizeof text, "PRO DJ LINK \xC2\xB7 NO NETWORK"); break;
    case Phase::Listening: std::snprintf(text, sizeof text, "PRO DJ LINK \xC2\xB7 LISTENING"); break;
    case Phase::NoNumber: std::snprintf(text, sizeof text, "PRO DJ LINK \xC2\xB7 NO FREE NUMBER"); break;
    case Phase::On:
        std::snprintf(text, sizeof text, "PRO DJ LINK \xC2\xB7 AS %d \xC2\xB7 %u.%u.%u.%u", link.number,
                      link.address[0], link.address[1], link.address[2], link.address[3]);
        break;
    }
    const bool warn = link.phase == Phase::NoNetwork || link.phase == Phase::NoNumber;
    dl.text(kRight, kHeaderY, Align::Right, TextStyleId::Caption, warn ? p.warn : p.muted, text);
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
        dl.fill({x + tk::space[2], kChipTop + kChipH - tk::space[2], w - 2 * tk::space[2], 3}, p.on);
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

    // The beat in the bar: beat 1 red, the others white, grey while it is paused.
    for (int b = 1; b <= 4; ++b)
    {
        const float x = kBeatsLeft + static_cast<float>(b - 1) * (kBeatSize + kBeatGap);
        const RectF r {x, kBeatsTop, kBeatSize, kBeatSize};
        const bool lit = b == link.barBeat;
        dl.fill(r, ! lit ? p.unlit : ! link.playing ? p.lineStrong : b == 1 ? p.first : p.text);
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
    dl.text(kWaveRight, kCaptionY, Align::Right, TextStyleId::Caption, p.muted, "LAST 4 S");
    dl.text(kRight, kCaptionY, Align::Right, TextStyleId::Caption, p.muted, "DBFS");
    static constexpr const char* kSides[] = {"L", "R"};
    for (int ch = 0; ch < 2; ++ch)
    {
        const float top = laneTop(ch), mid = top + kLaneH * 0.5f;
        const auto& level = view.lineInLevel[static_cast<std::size_t>(ch)];
        dl.text(kLeft, mid, Align::Left, TextStyleId::Label, p.muted, kSides[ch]);
        lane(dl, p, top, view.wave, ch);
        bar(dl, p, mid - kBarH * 0.5f, level);
        readout(dl, p, mid, level.peakDb);
    }
    const float tickTop = laneTop(1) + kLaneH * 0.5f + kBarH * 0.5f + tk::space[1];
    for (const float mark : kScaleMarks)
    {
        const float x = xOf(mark);
        dl.fill({x - 0.5f, tickTop, 1, static_cast<float>(tk::space[2])}, p.lineStrong);
        char text[8];
        std::snprintf(text, sizeof text, "%d", static_cast<int>(mark));
        dl.text(x, kScaleY, Align::Centre, TextStyleId::Caption, p.muted, text);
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
    linkStatus(dl, view.link, p);
    dl.fill({kLeft, kHeaderRuleY, kRight - kLeft, static_cast<float>(tk::borderHairline)}, p.line);

    chips(dl, view.link, p);
    followed(dl, view.link, ctx);
    lineIn(dl, view, p);

    dl.fill({kLeft, kFooterRuleY, kRight - kLeft, static_cast<float>(tk::borderHairline)}, p.line);
    dl.text(kLeft, kFooterY, Align::Left, TextStyleId::Caption, p.muted, view.status);
    if (! view.note.empty())
        dl.text(tk::canvasWidth * 0.5f, kFooterY, Align::Centre, TextStyleId::Caption, p.warn, view.note);
    dl.text(kRight, kFooterY, Align::Right, TextStyleId::Caption, p.muted, "SHIFT + BACK QUITS");
}
} // namespace gui::home
