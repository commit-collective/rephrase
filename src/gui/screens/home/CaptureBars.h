// Layout B: the input's last eight bars up to now, those a take is made of in red, and the pads it can go to.
#pragma once

#include "gui/core/Widget.h"
#include "gui/render/DrawList.h"
#include "gui/screens/home/HomeView.h"

#include <string>

namespace gui::home
{
void captureBars(DrawList& dl, const HomeView& view, const UiContext& ctx);
// What the bars are for right now, at the right of the title's row
std::string captureHint(const HomeView& view);
} // namespace gui::home
