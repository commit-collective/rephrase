// A list page, PROJECT or the snapshots: its rows as the settings page draws its own, what the keys do, and what is
// going on or the last note below.
#pragma once

#include "gui/core/Widget.h"
#include "gui/render/DrawList.h"
#include "gui/screens/home/HomeView.h"
#include "gui/screens/list/ListView.h"

namespace gui::list
{
class ListScreen
{
public:
    // `home` gives the system's state for the header and the last note.
    void build(DrawList& dl, const ListView& view, const home::HomeView& home, const UiContext& ctx) const;
};
} // namespace gui::list
