// A question over a page: its title, a line under it and the choices as buttons. A page that asks one holds it in its
// view, draws it last, and looks a touch up here.
#pragma once

#include "gui/core/Widget.h"
#include "gui/render/DrawList.h"
#include "gui/screens/home/HomeLayout.h"
#include "gui/theme/Theme.h"

#include <string>
#include <vector>

namespace gui::dialog
{
// The browse knob picks a choice and its push takes it
struct DialogView
{
    std::string title, text;
    std::vector<std::string> choices;
    int focus = 0;
};

inline constexpr float kDialogW = 560, kDialogH = 190;
inline constexpr home::Box kDialogBox{(tokens::canvasWidth - kDialogW) * 0.5f, (tokens::canvasHeight - kDialogH) * 0.5f,
                                      kDialogW, kDialogH};

inline home::Box choiceBox(int choice, int count) noexcept
{
    constexpr float kGap = 16, kPad = 24, kH = 48;
    const float w = (kDialogW - 2 * kPad - kGap * static_cast<float>(count - 1)) / static_cast<float>(count);
    return {kDialogBox.x + kPad + static_cast<float>(choice) * (w + kGap), kDialogBox.y + kDialogH - kPad - kH, w, kH};
}
// The choice at a touch, -1 for none
inline int choiceAt(int count, int x, int y) noexcept
{
    for (int i = 0; i < count; ++i)
        if (choiceBox(i, count).holds(x, y))
            return i;
    return -1;
}

void draw(DrawList& dl, const DialogView& d, const UiContext& ctx);
} // namespace gui::dialog
