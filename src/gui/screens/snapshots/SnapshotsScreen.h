// The SNAPSHOTS page: the 16 snapshots on the step keys as cards, each with the map of its pads, the buttons for the
// four ranges over them, and what is done with the one in focus under them.
#pragma once

#include "gui/screens/home/HomeScreen.h"

namespace gui::snapshots
{
// `focus`: the card in focus, 0 to 15. The rest is Home's: its snapshots, the header and the knobs' strip.
void build(DrawList& dl, int focus, const home::HomeView& home, const UiContext& ctx);
} // namespace gui::snapshots
