// The SLICE page's picture: the selected take's round, cut at its markers, with the slice that plays lit.
#pragma once

#include "gui/core/Widget.h"
#include "gui/render/DrawList.h"
#include "gui/screens/home/HomeView.h"

#include <string>

namespace gui::home
{
// How many slices its round has, for the line over it, and whether they play
std::string slicesText(const HomeView& view);
void sliceViewer(DrawList& dl, const HomeView& view, const UiContext& ctx, const RectF& r);
} // namespace gui::home
