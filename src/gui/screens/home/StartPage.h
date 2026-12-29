// The start page, shown when Rephrase starts and with SHIFT + HOME: the ways to the pages a set begins on.
#pragma once

#include "gui/core/Widget.h"
#include "gui/render/DrawList.h"
#include "gui/screens/home/HomeView.h"

namespace gui::home
{
void startPage(DrawList& dl, const HomeView& view, const UiContext& ctx);
} // namespace gui::home
