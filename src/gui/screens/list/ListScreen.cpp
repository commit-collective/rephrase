#include "gui/screens/list/ListScreen.h"

#include "gui/core/Control.h"
#include "gui/core/FitText.h"
#include "gui/screens/list/ListLayout.h"
#include "gui/screens/status/StatusHeader.h"
#include "gui/theme/Theme.h"

#include <algorithm>

namespace gui::list
{
namespace tk = ::gui::tokens;

namespace
{
constexpr float kRowPad = 12; // a row's text from its edges

void cell(DrawList& dl, const ListCell& c, float x, float y, Align align, float width, std::uint32_t colour,
          const UiContext& ctx)
{
    constexpr auto kStyle = TextStyleId::Heading;
    if (width <= 0)
        dl.text(x, y, align, kStyle, colour, c.text + c.end);
    else
        dl.text(x, y, align, kStyle, colour,
                fitted(ctx.measure, kStyle, c.text, width - (c.end.empty() ? 0 : ctx.measure(kStyle, c.end))) + c.end);
}

void dialog(DrawList& dl, const ListDialog& d, const UiContext& ctx)
{
    const auto& p = ctx.palette;
    constexpr RectF box{kDialogBox.x, kDialogBox.y, kDialogBox.w, kDialogBox.h};
    const float centre = box.x + box.w * 0.5f;
    dl.fill({0, 0, static_cast<float>(tk::canvasWidth), static_cast<float>(tk::canvasHeight)},
            ::gui::theme::withOpacity(p.bg, 0.7f));
    dl.fill(box, p.bg);
    dl.stroke(box, p.text, static_cast<float>(tk::borderHairline));
    dl.text(centre, box.y + 36, Align::Centre, TextStyleId::Heading, p.text,
            fitted(ctx.measure, TextStyleId::Heading, d.title, box.w - 2 * kRowPad));
    dl.text(centre, box.y + 76, Align::Centre, TextStyleId::BodyStrong, p.muted, d.text);
    for (std::size_t i = 0; i < d.choices.size(); ++i)
    {
        const bool focus = static_cast<int>(i) == d.focus;
        const auto at = dialogChoiceBox(static_cast<int>(i), static_cast<int>(d.choices.size()));
        const RectF b{at.x, at.y, at.w, at.h};
        if (focus)
            controlFill(dl, b, p.unlit);
        controlFrame(dl, b, focus ? p.accent : p.line,
                     static_cast<float>(focus ? tk::borderFocus : tk::borderHairline));
        dl.text(b.x + b.w * 0.5f, b.y + b.h * 0.5f, Align::Centre, TextStyleId::Heading, focus ? p.text : p.muted,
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
    const float top = rowsTop(view);
    const int shown = visibleRows(view);
    for (const auto& col : view.columns)
        dl.text(col.x, kRowsTop + kHeaderH * 0.5f, col.align, TextStyleId::Label, p.muted, col.header);
    const int count = static_cast<int>(view.rows.size());
    for (int i = view.top; i < std::min(count, view.top + shown); ++i)
    {
        const float y = top + static_cast<float>(i - view.top) * kRowH;
        const bool focus = i == view.focus;
        const RectF box{kRowsLeft, y + 2, kRowsRight - kRowsLeft, kRowH - 4};
        if (focus)
        {
            controlFill(dl, box, p.unlit);
            controlFrame(dl, box, p.accent, static_cast<float>(tk::borderFocus));
        }
        const auto colour = focus ? p.text : (i == view.accent ? p.accent : p.muted);
        const auto& cells = view.rows[static_cast<std::size_t>(i)];
        if (cells.size() == 1)
            cell(dl, cells[0], kRowsLeft + kRowPad, y + kRowH * 0.5f, Align::Left, kRowsRight - kRowsLeft - 2 * kRowPad,
                 colour, ctx);
        else
            for (std::size_t c = 0; c < std::min(cells.size(), view.columns.size()); ++c)
                cell(dl, cells[c], view.columns[c].x, y + kRowH * 0.5f, view.columns[c].align, view.columns[c].width,
                     colour, ctx);
    }
    if (count > shown) // where the list stands
    {
        const float h = static_cast<float>(shown) * kRowH;
        const float thumbH = h * static_cast<float>(shown) / static_cast<float>(count);
        const float thumbY = top + (h - thumbH) * static_cast<float>(view.top) / static_cast<float>(count - shown);
        dl.fill({kRowsRight + 6, top, 3, h}, p.unlit);
        dl.fill({kRowsRight + 6, thumbY, 3, thumbH}, p.muted);
    }
    for (std::size_t i = 0; i < view.actions.size(); ++i)
    {
        const auto at = actionBox(static_cast<int>(i));
        controlFrame(dl, {at.x, at.y, at.w, at.h}, p.line, static_cast<float>(tk::borderHairline));
        dl.text(at.x + at.w * 0.5f, at.y + at.h * 0.5f, Align::Centre, TextStyleId::Heading, p.text, view.actions[i]);
    }
    dl.fill({kRowsLeft, 438, kRowsRight - kRowsLeft, static_cast<float>(tk::borderHairline)}, p.line);
    dl.text(400, 451, Align::Centre, TextStyleId::Label, p.muted, view.hint);
    const bool busy = ! view.status.empty();
    dl.text(400, 468, Align::Centre, TextStyleId::Label, busy ? p.accent : p.muted, busy ? view.status : home.note);
    if (view.dialog)
        dialog(dl, *view.dialog, ctx);
}
} // namespace gui::list
