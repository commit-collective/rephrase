// The system's state at the top of the settings page: the app and its version, the renderer, Rephrase's place on
// Pro DJ Link and the system meter (CPU, DSP, RAM, frame time, frame rate, xruns).
#pragma once

#include "gui/core/Widget.h"
#include "gui/render/DrawList.h"
#include "gui/screens/home/HomeView.h"

#include <string_view>

namespace gui::status
{
// Draws `title` at the left of the header, the version and the renderer after it, and the link and the system meter
// in the right corner, between `left` and `right`.
void statusHeader(DrawList& dl, const home::HomeView& view, std::string_view title, float left, float right,
                  const UiContext& ctx);
} // namespace gui::status
