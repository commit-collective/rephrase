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
constexpr float kWordmarkY = 196, kVersionY = 292;
constexpr float kFooterRuleY = 700, kFooterY = 730;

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

    dl.text(kLeft, kWordmarkY, Align::Left, TextStyleId::Display, p.text, view.name);
    std::string version = "v";
    version += view.version;
    dl.text(kLeft + tk::space[1], kVersionY, Align::Left, TextStyleId::Value, p.accent, version);

    lineIn(dl, view, p);

    dl.fill({kLeft, kFooterRuleY, kRight - kLeft, static_cast<float>(tk::borderHairline)}, p.line);
    dl.text(kLeft, kFooterY, Align::Left, TextStyleId::Caption, p.muted, view.status);
    if (! view.note.empty())
        dl.text(tk::canvasWidth * 0.5f, kFooterY, Align::Centre, TextStyleId::Caption, p.warn, view.note);
    dl.text(kRight, kFooterY, Align::Right, TextStyleId::Caption, p.muted, "SHIFT + BACK QUITS");
}
} // namespace gui::home
