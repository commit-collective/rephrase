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
constexpr float kRuleY = 404, kMeterCaptionY = 452, kBarTop = 484, kBarH = 28, kBarGap = 16;
constexpr float kBarLeft = kLeft + 48, kBarRight = kRight - 152;
constexpr float kScaleY = kBarTop + 2 * kBarH + kBarGap + 28;
constexpr float kFooterRuleY = 700, kFooterY = 730;

// The meter's range, and where amber and red start.
constexpr float kFloorDb = -60, kWarnDb = -6, kClipDb = -1;
constexpr float kScaleMarks[] = {-60, -48, -36, -24, -18, -12, -6, -3, 0};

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
} // namespace

void HomeScreen::build(DrawList& dl, const HomeView& view, const UiContext& ctx) const
{
    const auto& p = ctx.palette;
    dl.fill({0, 0, static_cast<float>(tk::canvasWidth), static_cast<float>(tk::canvasHeight)}, p.bg);

    dl.text(kLeft, kWordmarkY, Align::Left, TextStyleId::Display, p.text, view.name);
    std::string version = "v";
    version += view.version;
    dl.text(kLeft + tk::space[1], kVersionY, Align::Left, TextStyleId::Value, p.accent, version);

    dl.fill({kLeft, kRuleY, kRight - kLeft, static_cast<float>(tk::borderHairline)}, p.line);
    dl.text(kLeft, kMeterCaptionY, Align::Left, TextStyleId::Label, p.muted, "LINE IN");
    dl.text(kRight, kMeterCaptionY, Align::Right, TextStyleId::Caption, p.muted, "DBFS");
    if (view.lineIn)
    {
        static constexpr const char* kSides[] = {"L", "R"};
        for (int ch = 0; ch < 2; ++ch)
        {
            const float top = kBarTop + static_cast<float>(ch) * (kBarH + kBarGap);
            const auto& level = view.lineInLevel[static_cast<std::size_t>(ch)];
            dl.text(kLeft, top + kBarH * 0.5f, Align::Left, TextStyleId::Label, p.muted, kSides[ch]);
            bar(dl, p, top, level);
            readout(dl, p, top + kBarH * 0.5f, level.peakDb);
        }
        for (const float mark : kScaleMarks)
        {
            const float x = xOf(mark);
            dl.fill({x - 0.5f, kBarTop + 2 * kBarH + kBarGap + tk::space[1], 1, static_cast<float>(tk::space[2])},
                    p.lineStrong);
            char text[8];
            std::snprintf(text, sizeof text, "%d", static_cast<int>(mark));
            dl.text(x, kScaleY, Align::Centre, TextStyleId::Caption, p.muted, text);
        }
    }
    else
        dl.text(kBarLeft, kBarTop + kBarH, Align::Left, TextStyleId::Label, p.warn, "NO LINE IN: THE AUDIO INPUT DID NOT OPEN");

    dl.fill({kLeft, kFooterRuleY, kRight - kLeft, static_cast<float>(tk::borderHairline)}, p.line);
    dl.text(kLeft, kFooterY, Align::Left, TextStyleId::Caption, p.muted, view.status);
    if (! view.note.empty())
        dl.text(tk::canvasWidth * 0.5f, kFooterY, Align::Centre, TextStyleId::Caption, p.warn, view.note);
    dl.text(kRight, kFooterY, Align::Right, TextStyleId::Caption, p.muted, "SHIFT + BACK QUITS");
}
} // namespace gui::home
