// The takes with a row of their own on A and C: those heard or about to be, those being recorded, and the selected one
// unless SELECTED TAKE is off.
#pragma once

#include "app/PadPage.h"
#include "gui/screens/home/HomeView.h"

#include <array>

namespace app
{
struct ShownTakes
{
    std::array<int, gui::home::kShownRows> pads{}; // 0 to 15, in the pads' order
    int count = 0;
    int hidden = 0; // those with no room left
};
ShownTakes shownTakes(const gui::home::TakesView& takes, const PadPage& page);
} // namespace app
