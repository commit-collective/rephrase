// The shape of what is pressed: pads, keys, buttons, choices and rows are round. What only shows something is square:
// panels, waveforms, timeline blocks, meters, labels. A state changes a control's colours, never its shape.
#pragma once

#include "gui/render/DrawList.h"
#include "gui/theme/Theme.h"

#include <algorithm>
#include <cstdint>

namespace gui
{
inline constexpr auto kControlRadius = static_cast<float>(tokens::borderRadius);

inline void controlFill(DrawList& dl, const RectF& r, std::uint32_t argb)
{
    dl.fill(r, argb, kControlRadius);
}
inline void controlFrame(DrawList& dl, const RectF& r, std::uint32_t argb, float width)
{
    dl.stroke(r, argb, width, kControlRadius);
}
// An outline drawn wholly inside `r`: a stroke grows out by half its width, so it goes in by as much
inline void controlMark(DrawList& dl, const RectF& r, std::uint32_t argb, float width)
{
    const float side = width * 0.5f;
    dl.stroke({r.x + side, r.y + side, r.w - width, r.h - width}, argb, width, std::max(kControlRadius - side, 0.0f));
}
} // namespace gui
