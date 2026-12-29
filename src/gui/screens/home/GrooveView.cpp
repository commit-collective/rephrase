#include "gui/screens/home/GrooveView.h"

#include "gui/core/Control.h"
#include "gui/screens/home/HomeLayout.h"
#include "gui/screens/home/PadDraw.h"
#include "gui/theme/Theme.h"

namespace gui::home
{
namespace
{
namespace tk = ::gui::tokens;

constexpr float kFaint = 0.06f; // a cell the pads do not play now

} // namespace

void grooveGrid(DrawList& dl, const HomeView& view, const UiContext& ctx)
{
    const auto& p = ctx.palette;
    for (int i = 0; i < kGrooveRows * kGroovePicks; ++i)
    {
        const auto row = static_cast<std::size_t>(kGrooveRows - 1 - i / kGroovePicks);
        const auto column = static_cast<std::size_t>(i % kGroovePicks);
        const auto& look = kGrooveLook[row];
        const Box b = grooveCellBox(i);
        const int pick = static_cast<int>(column) + 1;
        const bool on = view.groove.heard[row] == pick; // framed when it is its own, not VARY's
        controlFill(dl, {b.x, b.y, b.w, b.h},
                    opaque(look.rgb, on                                      ? 1.0f
                                     : view.groove.ready && view.groove.pads ? kGrooveCell[column]
                                                                             : kFaint));
        if (view.groove.pick[row] == pick)
            selectedMark(dl, {b.x, b.y, b.w, b.h}, p);
        if (column == 0)
            dl.text(b.x + 7, b.y + 15, Align::Left, TextStyleId::BodyStrong, on ? p.bg : p.text, look.name);
    }
}

void grooveNames(DrawList& dl, const HomeView& view, const UiContext& ctx)
{
    const auto& p = ctx.palette;
    const float y = kGrooveNamesY;
    float x = kGrooveWaveBox.x;
    for (std::size_t row = 0; row < kGrooveLook.size(); ++row)
        if (view.groove.heard[row] != 0)
        {
            const auto& look = kGrooveLook[row];
            dl.text(x, y, Align::Left, TextStyleId::BodyStrong, opaque(look.rgb), look.name);
            x += ctx.measure(TextStyleId::BodyStrong, look.name) + tk::space[3];
        }
    if (! view.groove.on())
        dl.text(x, y, Align::Left, TextStyleId::Label, p.muted,
                view.groove.pads ? "PADS PLAY VARIATIONS \xC2\xB7 HOLD ONE: A FILL" : "A PAD SELECTS A TAKE");
}
} // namespace gui::home
