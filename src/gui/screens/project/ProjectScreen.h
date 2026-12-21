// The PROJECT page: the saved sessions as a list, as the settings page draws its own, with what is going on and the
// last note below.
#pragma once

#include "gui/core/Widget.h"
#include "gui/render/DrawList.h"
#include "gui/screens/home/HomeView.h"
#include "gui/screens/project/ProjectView.h"

namespace gui::project
{
class ProjectScreen
{
public:
    // `home` gives the system's state for the header and the last note.
    void build(DrawList& dl, const ProjectView& view, const home::HomeView& home, const UiContext& ctx) const;
};
} // namespace gui::project
