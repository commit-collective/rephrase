// SAMPLING: the input's waveform with what a take keeps in red, its LAST and NEXT bars named there, and the pads.
#pragma once

#include "gui/core/Widget.h"
#include "gui/render/DrawList.h"
#include "gui/screens/home/HomeLayout.h"
#include "gui/screens/home/HomeView.h"

namespace gui::home
{
// The name over a stretch of bars, on the waveform's top edge
Box captureTagBox(const HomeView& view, const CaptureView::Bars& bars);
// Whether a touch, with a finger's height, is on the name of the bars a pad does not take now
bool otherTagAt(const HomeView& view, int x, int y);
void capturePage(DrawList& dl, const HomeView& view, const UiContext& ctx);
} // namespace gui::home
