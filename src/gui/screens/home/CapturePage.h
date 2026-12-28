// SAMPLING: the input's waveform with what a take keeps in red, LAST and NEXT, and the pads it can go to.
#pragma once

#include "gui/core/Widget.h"
#include "gui/render/DrawList.h"
#include "gui/screens/home/HomeView.h"

namespace gui::home
{
void capturePage(DrawList& dl, const HomeView& view, const UiContext& ctx);
} // namespace gui::home
