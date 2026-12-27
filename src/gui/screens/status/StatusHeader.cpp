#include "gui/screens/status/StatusHeader.h"

#include "gui/theme/Theme.h"

#include <algorithm>
#include <cstdio>
#include <string>

namespace gui::status
{
namespace
{
namespace tk = ::gui::tokens;
using home::LinkView;
using home::SystemView;

constexpr float kTitleY = 26, kLinkY = 14, kMetersY = 40;

// The system meter: small bars, each with a short label. The bar is grey and its line white while all is well, amber
// then red when high. CPU: all cores, the line the busiest. DSP: the average share of each audio period, the line the
// worst period of the last second. RAM: in use, the line the most since start. FRAME: a frame's drawing time against
// 16.7 ms, the line the slowest of the last second. Then the frame rate and the xruns. Without a draw list it only
// measures.
constexpr float kBarW = 26, kBarH = 8;

void meter(DrawList* dl, const tk::Palette& p, float& x, const UiContext& ctx, const char* label, float bar, float line,
           float amber, float red)
{
    const auto level = [&](float v, std::uint32_t fine) { return v >= red ? p.danger : v >= amber ? p.warn : fine; };
    if (dl != nullptr)
        dl->text(x, kMetersY, Align::Left, TextStyleId::Label, p.muted, label);
    x += ctx.measure(TextStyleId::Label, label) + tk::space[1];
    const float top = kMetersY - kBarH * 0.5f;
    if (dl != nullptr)
    {
        dl->fill({x, top, kBarW, kBarH}, p.unlit);
        dl->fill({x, top, kBarW * std::clamp(bar, 0.0f, 1.0f), kBarH}, level(bar, p.muted));
        const float at = std::min(x + kBarW * std::clamp(line, 0.0f, 1.0f), x + kBarW - 2);
        dl->fill({at, top - 2, 2, kBarH + 4}, level(line, p.text));
    }
    x += kBarW + tk::space[2];
}

constexpr float kHotC = 80; // the unit is hot

float systemMeter(DrawList* dl, const SystemView& s, float x, const UiContext& ctx)
{
    const auto& p = ctx.palette;
    meter(dl, p, x, ctx, "CPU", s.cpu, s.busiestCore, 0.75f, 0.9f);
    meter(dl, p, x, ctx, "DSP", s.dsp, s.dspPeak, 0.6f, 0.85f);
    const float total = s.ramTotalMb > 0 ? s.ramTotalMb : 1;
    meter(dl, p, x, ctx, "RAM", s.ramUsedMb / total, s.ramPeakMb / total, 0.8f, 0.9f);
    constexpr float kFrameMs = 1000.0f / 60.0f;
    meter(dl, p, x, ctx, "FRM", s.frameMs / kFrameMs, s.frameMaxMs / kFrameMs, 0.75f, 1.0f);
    char text[32];
    std::snprintf(text, sizeof text, "%.0f FPS", static_cast<double>(s.fps));
    if (dl != nullptr)
        dl->text(x, kMetersY, Align::Left, TextStyleId::Label, s.fps > 0 && s.fps < 55 ? p.warn : p.muted, text);
    x += ctx.measure(TextStyleId::Label, "00 FPS") + tk::space[2];
    std::snprintf(text, sizeof text, "XRUN %llu", static_cast<unsigned long long>(s.xruns));
    if (dl != nullptr)
        dl->text(x, kMetersY, Align::Left, TextStyleId::Label, s.xrunLately ? p.warn : p.muted, text);
    x += ctx.measure(TextStyleId::Label, text);
    if (s.celsius <= 0)
        return x;
    x += tk::space[2];
    std::snprintf(text, sizeof text,
                  "%.0f\xC2\xB0"
                  "C",
                  static_cast<double>(s.celsius));
    if (dl != nullptr)
        dl->text(x, kMetersY, Align::Left, TextStyleId::Label, s.celsius >= kHotC ? p.warn : p.muted, text);
    return x + ctx.measure(TextStyleId::Label, text);
}

// Rephrase's own place on the link, right-aligned on `right`.
void linkStatus(DrawList& dl, const LinkView& link, float right, const UiContext& ctx)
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
    dl.text(right, kLinkY, Align::Right, TextStyleId::Label, warn ? p.warn : p.muted, text);
}
} // namespace

void statusHeader(DrawList& dl, const home::HomeView& view, std::string_view title, float left, float right,
                  const UiContext& ctx)
{
    const auto& p = ctx.palette;
    dl.text(left, kTitleY, Align::Left, TextStyleId::Title, p.text, title);
    std::string version = "v";
    version += view.version;
    const float versionX = left + ctx.measure(TextStyleId::Title, title) + tk::space[4];
    dl.text(versionX, kTitleY, Align::Left, TextStyleId::ValueS, p.accent, version);
    dl.text(versionX + ctx.measure(TextStyleId::ValueS, version) + tk::space[4], kTitleY, Align::Left,
            TextStyleId::Label, p.muted, view.status);
    linkStatus(dl, view.link, right, ctx);
    const float meterW = systemMeter(nullptr, view.system, 0, ctx);
    (void)systemMeter(&dl, view.system, right - meterW, ctx);
}
} // namespace gui::status
