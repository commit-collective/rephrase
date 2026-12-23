// Where a list page's rows, its buttons, its question and the choices stand: ListScreen draws them there, and a touch
// is looked up there.
#pragma once

#include "gui/screens/home/HomeLayout.h"
#include "gui/screens/list/ListView.h"
#include "gui/screens/settings/SettingsView.h"
#include "gui/theme/Theme.h"

#include <algorithm>

namespace gui::list
{
// The rows where the settings page has them, below the column headers
using settings::kRowH;
using settings::kRowsLeft;
using settings::kRowsRight;
using settings::kRowsTop;
inline constexpr float kHeaderH = 24;

inline float rowsTop(const ListView& v) noexcept
{
    return v.columns.empty() ? kRowsTop : kRowsTop + kHeaderH;
}
// The rows on screen: one less where buttons stand under them
inline int visibleRows(const ListView& v) noexcept
{
    return v.actions.empty() ? settings::kVisibleRows : settings::kVisibleRows - 1;
}
// Scrolls for the focus to stay on screen
inline void keepFocusShown(ListView& v) noexcept
{
    v.top = std::clamp(v.top, std::max(0, v.focus - visibleRows(v) + 1), v.focus);
}
// The row at a touch, -1 for none
inline int rowAt(const ListView& v, int x, int y) noexcept
{
    const int last = std::min(static_cast<int>(v.rows.size()), v.top + visibleRows(v));
    for (int i = v.top; i < last; ++i)
        if (home::Box{kRowsLeft, rowsTop(v) + static_cast<float>(i - v.top) * kRowH, kRowsRight - kRowsLeft, kRowH}
                .holds(x, y))
            return i;
    return -1;
}
inline home::Box actionBox(int action) noexcept
{
    constexpr float kW = 160, kGap = 12;
    return {kRowsLeft + static_cast<float>(action) * (kW + kGap), 384, kW, 44};
}
inline int actionAt(const ListView& v, int x, int y) noexcept
{
    for (int i = 0; i < static_cast<int>(v.actions.size()); ++i)
        if (actionBox(i).holds(x, y))
            return i;
    return -1;
}

inline constexpr float kDialogW = 560, kDialogH = 190;
inline constexpr home::Box kDialogBox{(tokens::canvasWidth - kDialogW) * 0.5f, (tokens::canvasHeight - kDialogH) * 0.5f,
                                      kDialogW, kDialogH};

inline home::Box dialogChoiceBox(int choice, int count) noexcept
{
    constexpr float kGap = 16, kPad = 24, kH = 48;
    const float w = (kDialogW - 2 * kPad - kGap * static_cast<float>(count - 1)) / static_cast<float>(count);
    return {kDialogBox.x + kPad + static_cast<float>(choice) * (w + kGap), kDialogBox.y + kDialogH - kPad - kH, w, kH};
}
// The choice at a touch, -1 for none
inline int dialogChoiceAt(int count, int x, int y) noexcept
{
    for (int i = 0; i < count; ++i)
        if (dialogChoiceBox(i, count).holds(x, y))
            return i;
    return -1;
}
} // namespace gui::list
