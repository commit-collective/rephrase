// The settings page: Rephrase's settings as a list, the one in focus outlined, each with its value and a line saying
// what it does. A setting taken at the next start says so once changed.
#pragma once

#include "gui/core/Widget.h"
#include "gui/render/DrawList.h"
#include "gui/screens/home/HomeView.h"
#include "gui/screens/settings/SettingsView.h"

namespace gui::settings
{
class SettingsScreen
{
public:
    // `home` gives the system's state for the header.
    void build(DrawList& dl, const SettingsView& view, const home::HomeView& home, const UiContext& ctx) const;
};
} // namespace gui::settings
