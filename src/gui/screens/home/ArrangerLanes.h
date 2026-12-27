// The arranger page: the arrangement, a lane for each pad it has
#pragma once

#include "gui/core/Widget.h"
#include "gui/render/DrawList.h"
#include "gui/screens/home/HomeView.h"

namespace gui::home
{
void arrangerLanes(DrawList& dl, const HomeView& view, const UiContext& ctx);
} // namespace gui::home
