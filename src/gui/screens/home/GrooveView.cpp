#include "gui/screens/home/GrooveView.h"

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
void inside(DrawList& dl, const Box& b, std::uint32_t argb, float width)
{
    dl.stroke({b.x + width / 2, b.y + width / 2, b.w - width, b.h - width}, argb, width);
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
        const bool on = view.groove.pick[row] == static_cast<int>(column) + 1;
        dl.fill({b.x, b.y, b.w, b.h}, opaque(look.rgb, on ? 1.0f : view.groove.ready ? kGrooveCell[column] : 0.06f));
        if (on)
            inside(dl, b, p.text, 3);
        if (column == 0) // over the row's cells: it is wider than one
            dl.text(b.x + 6, b.y + 12, Align::Left, TextStyleId::Caption, on ? p.bg : p.text, look.name);
    }
}

void grooveStrip(DrawList& dl, const HomeView& view, const UiContext& ctx)
{
    const auto& p = ctx.palette;
    const bool grooving = view.takePage == TakePage::Groove;
    const Box mode = kGrooveModeBox, keep = kGrooveKeepBox;
    const float y = keep.y + keep.h * 0.5f;
    float x = kTimelineBox.x;
    for (std::size_t row = 0; row < kGrooveLook.size(); ++row)
        if (view.groove.pick[row] != 0)
        {
            const auto& look = kGrooveLook[row];
            dl.text(x, y, Align::Left, TextStyleId::Label, opaque(look.rgb), look.name);
            x += ctx.measure(TextStyleId::Label, look.name) + tk::space[3];
        }
    if (grooving && ! view.groove.on())
        dl.text(x, y, Align::Left, TextStyleId::Label, p.muted, "PADS PLAY VARIATIONS");
    if (grooving)
        dl.fill({mode.x, mode.y, mode.w, mode.h}, p.text);
    else
        inside(dl, mode, p.text, static_cast<float>(tk::borderHairline));
    dl.text(mode.x + mode.w * 0.5f, y, Align::Centre, TextStyleId::Label, grooving ? p.bg : p.text, "REGROOVE");
    if (! grooving)
        return;
    inside(dl, keep, view.groove.ready ? p.text : p.line, static_cast<float>(tk::borderHairline));
    dl.text(keep.x + keep.w * 0.5f, y, Align::Centre, TextStyleId::Label, view.groove.ready ? p.text : p.muted, "KEEP");
}
} // namespace gui::home
