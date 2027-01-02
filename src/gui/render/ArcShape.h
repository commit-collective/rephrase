// An Arc as both renderers draw it, in surface pixels: a part of a ring, its ends cut straight across and its edges
// smooth. Angles are in degrees, 0 to the right and 90 up. Tested in tests/arc_shape_test.cpp.
#pragma once

#include "gui/render/Renderer.h"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <span>

namespace gui
{
struct ArcShape
{
    float x = 0, y = 0, radius = 0, halfWidth = 0; // of the line through the ring's middle
    float middle = 0, half = 0;                    // radians: the arc's middle, and how far it goes each way
    bool whole = false;                            // all the way round: no ends

    ArcShape(const DrawCmd& c, std::span<const float> fromSweep, const CanvasTransform& t) noexcept
        : x(t.offsetX + (c.rect.x + c.radius) * t.scale), y(t.offsetY + (c.rect.y + c.radius) * t.scale),
          radius(c.radius * t.scale), halfWidth(0.5f * c.strokeWidth * t.scale),
          whole(std::fabs(fromSweep[1]) >= 360.0f)
    {
        constexpr float kRadians = std::numbers::pi_v<float> / 180.0f;
        middle = (fromSweep[0] + 0.5f * fromSweep[1]) * kRadians;
        if (halfWidth >= radius) // no hole left: a disc, without an edge at its centre
        {
            halfWidth += radius;
            radius = 0;
        }
        half = whole ? std::numbers::pi_v<float> : 0.5f * std::fabs(fromSweep[1]) * kRadians;
    }
    // The ring's edges, with room for the soft ones
    float inside() const noexcept { return std::max(0.0f, radius - halfWidth - 1.0f); }
    float outside() const noexcept { return radius + halfWidth + 1.0f; }
    // Half the arc's length at `away` from the centre. Without ends, further than any pixel looks.
    float reach(float away) const noexcept { return whole ? 1e4f : half * away; }
    // How much of the pixel around a point the arc covers, 0 to 1. The fragment shader works out the same.
    float coverage(float px, float py) const noexcept
    {
        const float away = std::hypot(px - x, y - py);
        const float turn = std::remainder(std::atan2(y - py, px - x) - middle, 2.0f * std::numbers::pi_v<float>);
        const float dx = std::fabs(turn) * away - reach(away), dy = std::fabs(away - radius) - halfWidth;
        const float d = std::hypot(std::max(dx, 0.0f), std::max(dy, 0.0f)) + std::min(std::max(dx, dy), 0.0f);
        return std::clamp(0.5f - d, 0.0f, 1.0f);
    }
};
} // namespace gui
