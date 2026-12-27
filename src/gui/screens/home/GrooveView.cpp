#include "gui/screens/home/GrooveView.h"

#include "gui/core/Control.h"
#include "gui/screens/home/HomeLayout.h"
#include "gui/theme/Theme.h"

namespace gui::home
{
namespace
{
namespace tk = ::gui::tokens;

std::uint32_t opaque(std::uint32_t rgb, float opacity = 1) noexcept
{
    return ::gui::theme::withOpacity(0xFF000000u | rgb, opacity);
}
} // namespace

void grooveGrid(DrawList& dl, const HomeView& view, const UiContext& ctx)
{
    const auto& p = ctx.palette;
    for (int i = 0; i < kGrooveRows * kGroovePicks; ++i)
    {
        const auto row = static_cast<std::size_t>(kGrooveRows - 1 - i / kGroovePicks);
        const auto column = static_cast<std::size_t>(i % kGroovePicks);
        const auto& look = kGrooveLook[row];
        const Box b = miniPadBox(i);
        const int pick = static_cast<int>(column) + 1;
        const bool on = view.groove.heard[row] == pick; // framed when it is its own, not VARY's
        controlFill(dl, {b.x, b.y, b.w, b.h},
                    opaque(look.rgb, on                  ? 1.0f
                                     : view.groove.ready ? kGrooveCell[column]
                                                         : 0.06f));
        if (view.groove.pick[row] == pick)
            controlMark(dl, {b.x, b.y, b.w, b.h}, p.text, 3);
        if (column == 0) // over the row's cells: it is wider than one
            dl.text(b.x + 6, b.y + 12, Align::Left, TextStyleId::Caption, on ? p.bg : p.text, look.name);
    }
}

void grooveStrip(DrawList& dl, const HomeView& view, const UiContext& ctx)
{
    const auto& p = ctx.palette;
    const bool grooving = view.takePage == TakePage::Groove;
    const Box mode = kGrooveModeBox;
    const float y = mode.y + mode.h * 0.5f;
    float x = kTimelineBox.x;
    for (std::size_t row = 0; row < kGrooveLook.size(); ++row)
        if (view.groove.heard[row] != 0)
        {
            const auto& look = kGrooveLook[row];
            dl.text(x, y, Align::Left, TextStyleId::Label, opaque(look.rgb), look.name);
            x += ctx.measure(TextStyleId::Label, look.name) + tk::space[3];
        }
    if (grooving && ! view.groove.on())
        dl.text(x, y, Align::Left, TextStyleId::Label, p.muted, "PADS PLAY VARIATIONS");
    if (grooving)
        controlFill(dl, {mode.x, mode.y, mode.w, mode.h}, p.text);
    else
        controlMark(dl, {mode.x, mode.y, mode.w, mode.h}, p.text, static_cast<float>(tk::borderHairline));
    dl.text(mode.x + mode.w * 0.5f, y, Align::Centre, TextStyleId::Label, grooving ? p.bg : p.text, "REGROOVE");
}
} // namespace gui::home
