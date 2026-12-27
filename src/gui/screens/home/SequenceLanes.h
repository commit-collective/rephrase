// Layout A: the whole sequence of what is heard, standing still, with a row for each take and the playhead crossing.
#pragma once

#include "gui/core/Widget.h"
#include "gui/render/DrawList.h"
#include "gui/screens/home/HomeView.h"

namespace gui::home
{
void sequenceLanes(DrawList& dl, const HomeView& view, const UiContext& ctx);
} // namespace gui::home
