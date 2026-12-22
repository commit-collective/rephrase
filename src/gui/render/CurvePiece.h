// A curve between two of its points, in surface pixels, as both renderers draw it: upright strips side by side, so no
// pixel is blended twice where two pieces meet. Tested in tests/curve_test.cpp.
#pragma once

#include "gui/render/Renderer.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <span>

namespace gui
{
struct CurvePiece
{
    float x0 = 0, x1 = 0, y0 = 0, y1 = 0;
    float across = 1;               // the share of an upright distance that is square to the line
    float halfWidth = 0;            // of the line
    float middle = 0, halfTall = 0; // no part of the line is further up or down: a peak keeps its height

    CurvePiece(const DrawCmd& c, std::span<const float> ys, std::size_t i, const CanvasTransform& t) noexcept
    {
        const float step = c.rect.w / static_cast<float>(ys.size() - 1);
        const auto y = [&](std::size_t k) { return t.offsetY + ys[k] * t.scale; };
        x0 = t.offsetX + (c.rect.x + step * static_cast<float>(i)) * t.scale;
        x1 = x0 + step * t.scale;
        y0 = y(i);
        y1 = y(i + 1);
        across = (x1 - x0) / std::hypot(x1 - x0, y1 - y0);
        halfWidth = 0.5f * c.strokeWidth * t.scale;
        // The points on either side count too: a steep straight line goes on beyond this piece
        const float before = y(i > 0 ? i - 1 : 0), after = y(std::min(i + 2, ys.size() - 1));
        const float top = std::min({y0, y1, before, after}), bottom = std::max({y0, y1, before, after});
        middle = 0.5f * (top + bottom);
        halfTall = 0.5f * (bottom - top) + halfWidth;
    }
    float at(float x) const noexcept { return y0 + (y1 - y0) * (x - x0) / (x1 - x0); }
    // How far up and down from the line a pixel's centre can still be in it, its soft edge included
    float reach() const noexcept { return (halfWidth + 0.5f) / across; }
    // How much of the pixel around a point the line covers, 0 to 1. The fragment shader works out the same.
    float coverage(float x, float y) const noexcept
    {
        const float dx = std::fabs(y - middle) - halfTall, dy = std::fabs(y - at(x)) * across - halfWidth;
        const float d = std::hypot(std::max(dx, 0.0f), std::max(dy, 0.0f)) + std::min(std::max(dx, dy), 0.0f);
        return std::clamp(0.5f - d, 0.0f, 1.0f);
    }
};
} // namespace gui
