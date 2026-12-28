// The input's waveform around now, with what a take keeps from it, for SAMPLING and the start screen.
#pragma once

#include "gui/core/Widget.h"
#include "gui/render/DrawList.h"
#include "gui/screens/home/HomeView.h"

namespace gui::home
{
// A stretch of the input, in its beats from now, none when empty
struct InputSpan
{
    float from = 0, to = 0;
};
// The whole timeline across `r`, with the bars of the input, what a take keeps in red and the loop in orange
void inputWave(DrawList& dl, const HomeView& view, const UiContext& ctx, const RectF& r, InputSpan kept,
               InputSpan loop = {});
} // namespace gui::home
