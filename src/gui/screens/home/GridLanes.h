// Layout C: the decks that are heard, the takes and MAIN on one grid, the master's bars.
#pragma once

#include "gui/core/Widget.h"
#include "gui/render/DrawList.h"
#include "gui/screens/home/HomeView.h"

namespace gui::home
{
void gridLanes(DrawList& dl, const HomeView& view, const UiContext& ctx);
} // namespace gui::home
