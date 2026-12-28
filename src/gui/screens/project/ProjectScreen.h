// The PROJECT page: NEW, SAVE NEW and SAVE OVER as large buttons at the left, the sessions at the right with their
// buttons under them, and a question over it all when one is asked.
#pragma once

#include "gui/screens/home/HomeScreen.h"
#include "gui/screens/project/ProjectView.h"

namespace gui::project
{
// `home` gives the header, the knobs' strip and the last note
void build(DrawList& dl, const ProjectView& view, const home::HomeView& home, const UiContext& ctx);
} // namespace gui::project
