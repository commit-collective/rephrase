#include "gui/screens/project/ProjectScreen.h"

#include "gui/screens/settings/SettingsView.h"
#include "gui/screens/status/StatusHeader.h"
#include "gui/theme/Theme.h"

#include <algorithm>

namespace gui::project
{
namespace tk = ::gui::tokens;
// The rows where the settings page has them
using settings::kRowH;
using settings::kRowsLeft;
using settings::kRowsRight;
using settings::kRowsTop;
using settings::kVisibleRows;

void ProjectScreen::build(DrawList& dl, const ProjectView& view, const home::HomeView& home,
                          const UiContext& ctx) const
{
    const auto& p = ctx.palette;
    dl.fill({0, 0, static_cast<float>(tk::canvasWidth), static_cast<float>(tk::canvasHeight)}, p.bg);
    status::statusHeader(dl, home, "PROJECT", kRowsLeft, kRowsRight, ctx);
    dl.fill({kRowsLeft, 52, kRowsRight - kRowsLeft, static_cast<float>(tk::borderHairline)}, p.line);

    const int count = static_cast<int>(view.rows.size());
    for (int i = view.top; i < std::min(count, view.top + kVisibleRows); ++i)
    {
        const float y = kRowsTop + static_cast<float>(i - view.top) * kRowH;
        const bool focus = i == view.focus;
        const RectF box{kRowsLeft, y + 2, kRowsRight - kRowsLeft, kRowH - 4};
        if (focus)
        {
            dl.fill(box, p.unlit);
            dl.stroke(box, p.accent, static_cast<float>(tk::borderFocus));
        }
        dl.text(kRowsLeft + 12, y + kRowH * 0.5f, Align::Left, TextStyleId::Heading,
                focus ? p.text : (i == 0 ? p.accent : p.muted), view.rows[static_cast<std::size_t>(i)]);
    }
    if (count > kVisibleRows) // where the list stands
    {
        const float h = kVisibleRows * kRowH;
        const float thumbH = h * static_cast<float>(kVisibleRows) / static_cast<float>(count);
        const float thumbY =
            kRowsTop + (h - thumbH) * static_cast<float>(view.top) / static_cast<float>(count - kVisibleRows);
        dl.fill({kRowsRight + 6, kRowsTop, 3, h}, p.unlit);
        dl.fill({kRowsRight + 6, thumbY, 3, thumbH}, p.muted);
    }
    dl.fill({kRowsLeft, 438, kRowsRight - kRowsLeft, static_cast<float>(tk::borderHairline)}, p.line);
    dl.text(400, 451, Align::Centre, TextStyleId::Label, p.muted,
            view.focus == 0 ? "PUSH: SAVE THE PADS AS A NEW SESSION    BACK: LEAVE"
                            : "PUSH: LOAD IT, NUDGE - UNDOES    BACK: LEAVE");
    const bool busy = ! view.status.empty();
    dl.text(400, 468, Align::Centre, TextStyleId::Label, busy ? p.accent : p.muted,
            busy ? view.status : home.note);
}
} // namespace gui::project
