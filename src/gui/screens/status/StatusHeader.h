// The top of the settings, the lists and the keyboard: the page's name, the app's version, the renderer and Rephrase's
// place on Pro DJ Link.
#pragma once

#include "gui/core/Widget.h"
#include "gui/render/DrawList.h"
#include "gui/screens/home/HomeView.h"

#include <string_view>

namespace gui::status
{
// Between `left` and `right`
void statusHeader(DrawList& dl, const home::HomeView& view, std::string_view title, float left, float right,
                  const UiContext& ctx);
} // namespace gui::status
