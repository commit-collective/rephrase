// The start screen, while the session is empty: what the input gives, and the three ways to begin.
#pragma once

#include "gui/core/Widget.h"
#include "gui/render/DrawList.h"
#include "gui/screens/home/HomeView.h"

namespace gui::home
{
void startPage(DrawList& dl, const HomeView& view, const UiContext& ctx);
} // namespace gui::home
