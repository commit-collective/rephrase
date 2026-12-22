// Where a list page's question and its choices stand: ListScreen draws them there, and a touch is looked up there.
#pragma once

#include "gui/screens/home/HomeLayout.h"
#include "gui/theme/Theme.h"

namespace gui::list
{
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
