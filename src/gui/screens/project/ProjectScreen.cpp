#include "gui/screens/project/ProjectScreen.h"

#include "gui/core/Button.h"
#include "gui/core/FitText.h"
#include "gui/screens/home/LaneDraw.h"
#include "gui/screens/project/ProjectLayout.h"
#include "gui/screens/project/SessionRowDraw.h"
#include "gui/theme/Theme.h"

#include <algorithm>

namespace gui::project
{
namespace tk = ::gui::tokens;

namespace
{
using home::rectOf;

void sessions(DrawList& dl, const ProjectView& view, const UiContext& ctx)
{
    const auto& p = ctx.palette;
    const int count = static_cast<int>(view.sessions.size());
    for (int i = 0; i < std::min(kVisibleRows, count - view.top); ++i)
        sessionRow(dl, view.sessions[static_cast<std::size_t>(view.top + i)], rectOf(rowBox(i)),
                   view.top + i == view.focus, ctx);
    if (count <= kVisibleRows)
        return;
    // Where the list stands
    constexpr float kW = 4, kH = (kVisibleRows - 1) * kRowPitch + kRowH;
    const float x = home::kScreenRight - kW, share = kH / static_cast<float>(count);
    dl.fill({x, kListTop, kW, kH}, p.unlit);
    dl.fill({x, kListTop + share * static_cast<float>(view.top), kW, share * kVisibleRows}, p.muted);
}
} // namespace

void build(DrawList& dl, const ProjectView& view, const home::HomeView& home, const UiContext& ctx)
{
    const auto& p = ctx.palette;
    home::pageAround(dl, home, {view.unsaved ? "PROJECT *" : "PROJECT", view.status, view.count, home::kScreenRight},
                     ctx);
    constexpr std::array<const char*, kKeys> kNames{"NEW", "SAVE NEW", "SAVE OVER", "LOAD", "RENAME", "DELETE"};
    for (int i = 0; i < kKeys; ++i)
    {
        const auto n = static_cast<std::size_t>(i);
        const auto key = static_cast<Key>(i);
        const RectF r = rectOf(keyBox(key));
        ButtonLook look{key == Key::Load ? p.on : 0, key == Key::Delete ? p.danger : 0, view.there[n], key == view.key};
        button(dl, p, r, kNames[n], look, n < view.under.size() ? -12.0f : 0.0f);
        if (n < view.under.size())
            dl.text(r.x + r.w * 0.5f, r.y + r.h * 0.5f + 18, Align::Centre, TextStyleId::Label, p.muted, view.under[n]);
    }
    sessions(dl, view, ctx);
    if (view.dialog)
        dialog::draw(dl, *view.dialog, ctx);
}
} // namespace gui::project
