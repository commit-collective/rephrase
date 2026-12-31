// The LIBRARY page's drawing
#pragma once

#include "gui/core/Widget.h"
#include "gui/render/DrawList.h"
#include "gui/screens/home/HomeView.h"
#include "gui/screens/library/LibraryView.h"

namespace gui::library
{
void build(DrawList& dl, const LibraryView& view, const home::HomeView& home, const UiContext& ctx);
} // namespace gui::library
