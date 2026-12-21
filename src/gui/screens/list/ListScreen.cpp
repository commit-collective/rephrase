#include "gui/screens/list/ListScreen.h"

#include "gui/screens/settings/SettingsView.h"
#include "gui/screens/status/StatusHeader.h"
#include "gui/theme/Theme.h"

#include <algorithm>

namespace gui::list
{
namespace tk = ::gui::tokens;
// The rows where the settings page has them
using settings::kRowH;
using settings::kRowsLeft;
using settings::kRowsRight;
using settings::kRowsTop;
using settings::kVisibleRows;
constexpr float kHeaderH = 24; // the column headers, over the rows

void ListScreen::build(DrawList& dl, const ListView& view, const home::HomeView& home, const UiContext& ctx) const
{
    const auto& p = ctx.palette;
    dl.fill({0, 0, static_cast<float>(tk::canvasWidth), static_cast<float>(tk::canvasHeight)}, p.bg);
    status::statusHeader(dl, home, view.title, kRowsLeft, kRowsRight, ctx);
    dl.fill({kRowsLeft, 52, kRowsRight - kRowsLeft, static_cast<float>(tk::borderHairline)}, p.line);

    // The headers over the columns, the rows below them
    const float top = view.columns.empty() ? kRowsTop : kRowsTop + kHeaderH;
    for (const auto& col : view.columns)
        dl.text(col.x, kRowsTop + kHeaderH * 0.5f, col.align, TextStyleId::Label, p.muted, col.header);
    const int count = static_cast<int>(view.rows.size());
    for (int i = view.top; i < std::min(count, view.top + kVisibleRows); ++i)
    {
        const float y = top + static_cast<float>(i - view.top) * kRowH;
        const bool focus = i == view.focus;
        const RectF box{kRowsLeft, y + 2, kRowsRight - kRowsLeft, kRowH - 4};
        if (focus)
        {
            dl.fill(box, p.unlit);
            dl.stroke(box, p.accent, static_cast<float>(tk::borderFocus));
        }
        const auto colour = focus ? p.text : (i == view.accent ? p.accent : p.muted);
        const auto& cells = view.rows[static_cast<std::size_t>(i)];
        for (std::size_t c = 0; c < cells.size(); ++c)
            if (c < view.columns.size())
                dl.text(view.columns[c].x, y + kRowH * 0.5f, view.columns[c].align, TextStyleId::Heading, colour,
                        cells[c]);
            else if (c == 0)
                dl.text(kRowsLeft + 12, y + kRowH * 0.5f, Align::Left, TextStyleId::Heading, colour, cells[c]);
    }
    if (count > kVisibleRows) // where the list stands
    {
        const float h = kVisibleRows * kRowH;
        const float thumbH = h * static_cast<float>(kVisibleRows) / static_cast<float>(count);
        const float thumbY =
            top + (h - thumbH) * static_cast<float>(view.top) / static_cast<float>(count - kVisibleRows);
        dl.fill({kRowsRight + 6, top, 3, h}, p.unlit);
        dl.fill({kRowsRight + 6, thumbY, 3, thumbH}, p.muted);
    }
    dl.fill({kRowsLeft, 438, kRowsRight - kRowsLeft, static_cast<float>(tk::borderHairline)}, p.line);
    dl.text(400, 451, Align::Centre, TextStyleId::Label, p.muted, view.hint);
    const bool busy = ! view.status.empty();
    dl.text(400, 468, Align::Centre, TextStyleId::Label, busy ? p.accent : p.muted, busy ? view.status : home.note);
}
} // namespace gui::list
