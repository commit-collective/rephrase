// The FX page's picture: the selected take's three effects in the order they play, and MAIN's under them.
#pragma once

#include "gui/core/Widget.h"
#include "gui/render/DrawList.h"
#include "gui/screens/home/HomeView.h"

namespace gui::home
{
void fxChainView(DrawList& dl, const HomeView& view, const UiContext& ctx);
} // namespace gui::home
