// CONTROLS in the settings: the pages as buttons with their keys, or the list of shortcuts
#pragma once

#include "gui/core/Widget.h"
#include "gui/render/DrawList.h"
#include "gui/screens/settings/ControlsView.h"

namespace gui::settings
{
// `focus`: the page the browse knob is on, or after the last one how far the shortcuts are scrolled
void controlsScreen(DrawList& dl, const ControlsView& view, int focus, const UiContext& ctx);
} // namespace gui::settings
