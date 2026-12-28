// Layout B: the pads as they are on the panel, big, and the page of snapshots on the step keys under them.
#pragma once

#include "gui/core/Widget.h"
#include "gui/render/DrawList.h"
#include "gui/screens/home/HomeView.h"

namespace gui::home
{
void padsView(DrawList& dl, const HomeView& view, const UiContext& ctx);
} // namespace gui::home
