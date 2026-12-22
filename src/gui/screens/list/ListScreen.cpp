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

namespace
{
void dialog(DrawList& dl, const ListDialog& d, const UiContext& ctx)
{
    const auto& p = ctx.palette;
    constexpr float w = 560, h = 190, gap = 16, pad = 24, buttonH = 48;
    constexpr RectF box{(tk::canvasWidth - w) * 0.5f, (tk::canvasHeight - h) * 0.5f, w, h};
    const float centre = box.x + w * 0.5f;
    dl.fill({0, 0, static_cast<float>(tk::canvasWidth), static_cast<float>(tk::canvasHeight)},
            ::gui::theme::withOpacity(p.bg, 0.7f));
    dl.fill(box, p.bg);
    dl.stroke(box, p.text, static_cast<float>(tk::borderHairline));
    dl.text(centre, box.y + 36, Align::Centre, TextStyleId::Heading, p.text, d.title);
    dl.text(centre, box.y + 76, Align::Centre, TextStyleId::Label, p.muted, d.text);
    const auto count = static_cast<float>(d.choices.size());
    const float each = (w - 2 * pad - gap * (count - 1)) / count;
    for (std::size_t i = 0; i < d.choices.size(); ++i)
    {
        const bool focus = static_cast<int>(i) == d.focus;
        const RectF b{box.x + pad + static_cast<float>(i) * (each + gap), box.y + h - pad - buttonH, each, buttonH};
        if (focus)
            dl.fill(b, p.unlit);
        dl.stroke(b, focus ? p.accent : p.line, static_cast<float>(focus ? tk::borderFocus : tk::borderHairline));
        dl.text(b.x + each * 0.5f, b.y + buttonH * 0.5f, Align::Centre, TextStyleId::Heading, focus ? p.text : p.muted,
                d.choices[i]);
    }
}
} // namespace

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
    if (view.dialog)
        dialog(dl, *view.dialog, ctx);
}
} // namespace gui::list
