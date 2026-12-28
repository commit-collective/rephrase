#include "gui/screens/status/StatusHeader.h"

#include "gui/theme/Theme.h"

#include <cstdio>
#include <string>

namespace gui::status
{
namespace
{
namespace tk = ::gui::tokens;
using home::LinkView;

constexpr float kTitleY = 26, kLinkY = 26;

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
}
} // namespace gui::status
