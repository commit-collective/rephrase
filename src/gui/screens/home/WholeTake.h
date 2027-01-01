// A whole take in a box, with the part of it that plays: over SLICE's and HOT SLICE's waveform, and on view B's pads.
#pragma once

#include "gui/core/Widget.h"
#include "gui/render/DrawList.h"
#include "gui/screens/home/HomeView.h"

#include <span>

namespace gui::home
{
// A marker's line in a waveform: the ones on a beat stand out
void markerLine(DrawList& dl, const UiContext& ctx, float x, float y, float h, float beats, float opacity);

// The part START and LENGTH loop is lit between two lines, the rest is dim, and the playhead moves in it while the take
// is heard. The loop is drawn as POSITION moves it. `lineBeats` is the size of the slices to mark in it, 0 for none.
// `behind` is drawn dim behind it, when it is given.
void wholeTake(DrawList& dl, const UiContext& ctx, const TakeCell& c, std::span<const base::WaveColumn> wave,
               const RectF& r, WaveStyle style, float lineBeats, std::uint32_t headInk,
               std::span<const base::WaveColumn> behind = {});
} // namespace gui::home
