#include "gui/screens/settings/SettingsScreen.h"

#include "gui/core/Control.h"
#include "gui/screens/status/StatusHeader.h"
#include "gui/theme/Theme.h"

#include <algorithm>
#include <string>

namespace gui::settings
{
namespace tk = ::gui::tokens;

void SettingsScreen::build(DrawList& dl, const SettingsView& view, const home::HomeView& home,
                           const UiContext& ctx) const
{
    const auto& p = ctx.palette;
    dl.fill({0, 0, static_cast<float>(tk::canvasWidth), static_cast<float>(tk::canvasHeight)}, p.bg);
    status::statusHeader(dl, home, "SETTINGS", kRowsLeft, kRowsRight, ctx);
    dl.fill({kRowsLeft, 52, kRowsRight - kRowsLeft, static_cast<float>(tk::borderHairline)}, p.line);

    const int count = static_cast<int>(view.rows.size());
    for (int i = view.top; i < std::min(count, view.top + kVisibleRows); ++i)
    {
        const auto& r = view.rows[static_cast<std::size_t>(i)];
        const float y = kRowsTop + static_cast<float>(i - view.top) * kRowH;
        const bool focus = i == view.focus;
        const RectF box{kRowsLeft, y + 2, kRowsRight - kRowsLeft, kRowH - 4};
        if (focus)
        {
            controlFill(dl, box, p.unlit);
            controlFrame(dl, box, p.accent, static_cast<float>(tk::borderFocus));
        }
        // The name at the left and the value at the right, large enough to read from a step back
        const float middle = y + kRowH * 0.5f;
        dl.text(kRowsLeft + 12, middle, Align::Left, TextStyleId::Heading, focus ? p.text : p.muted, r.label);
        if (focus && view.editing) // being changed: the value lit, between marks
        {
            dl.fill({kRowsRight - 320, middle - 12, 314, 24}, p.accent);
            dl.text(kRowsRight - 12, middle, Align::Right, TextStyleId::Value, p.bg, "< " + r.value + " >");
        }
        else
            dl.text(kRowsRight - 12, middle, Align::Right, TextStyleId::Value, focus ? p.accent : p.text, r.value);
    }
    // Where the list stands, when it is longer than the screen
    if (count > kVisibleRows)
    {
        const float h = kVisibleRows * kRowH, y0 = kRowsTop;
        const float thumbH = h * static_cast<float>(kVisibleRows) / static_cast<float>(count);
        const float thumbY =
            y0 + (h - thumbH) * static_cast<float>(view.top) / static_cast<float>(count - kVisibleRows);
        dl.fill({kRowsRight + 6, y0, 3, h}, p.unlit);
        dl.fill({kRowsRight + 6, thumbY, 3, thumbH}, p.muted);
    }
    // What the row in focus does, and when a change to it is taken
    if (view.focus >= 0 && view.focus < count)
    {
        const auto& r = view.rows[static_cast<std::size_t>(view.focus)];
        dl.text(kRowsLeft + 12, kDetailY, Align::Left, TextStyleId::Body, p.text, r.description);
        if (r.atStart)
            dl.text(kRowsLeft + 12, kDetailY + 20, Align::Left, TextStyleId::Label, r.changed ? p.warn : p.muted,
                    r.changed ? "CHANGED, TAKEN AT THE NEXT START" : "TAKEN AT START");
    }
    dl.fill({kRowsLeft, 438, kRowsRight - kRowsLeft, static_cast<float>(tk::borderHairline)}, p.line);
    dl.text(400, 451, Align::Centre, TextStyleId::Label, p.muted,
            view.editing ? "TURN: CHANGE    PUSH: KEEP    BACK: CANCEL"
                         : "TURN: CHOOSE    PUSH: CHANGE    HOME OR BACK: LEAVE");
    dl.text(400, 468, Align::Centre, TextStyleId::Label, view.note.empty() ? p.muted : p.warn,
            view.note.empty() ? "KEPT IN " + view.file : view.note);
}
} // namespace gui::settings
