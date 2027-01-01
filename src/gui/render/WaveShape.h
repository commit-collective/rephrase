// A Wave as both renderers draw it, in surface pixels: where it goes, and how much of a pixel a column's colours cover.
// The fragment shader works out the same. Tested in tests/wave_shape_test.cpp.
#pragma once

#include "gui/render/Renderer.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <span>

namespace gui
{
struct WaveShape
{
    float x0 = 0, x1 = 0, top = 0, bottom = 0; // what it can reach, its soft edge included
    float middle = 0, reach = 0;
    float least = 0; // silence is still a line, a pixel thick

    WaveShape(const DrawCmd& c, const CanvasTransform& t) noexcept
        : x0(std::round(t.offsetX + c.rect.x * t.scale)), x1(x0 + std::round(c.rect.w * t.scale)),
          reach(c.radius * t.scale)
    {
        const bool both = c.side == WaveSide::Both;
        const float line = c.side == WaveSide::Up ? c.rect.bottom() : c.rect.y + (both ? c.rect.h * 0.5f : 0);
        const float y = t.offsetY + line * t.scale;
        // Mirrored, the line runs through the middle of a row of pixels. One side starts between two rows.
        middle = both ? std::floor(y) + 0.5f : std::round(y);
        least = both ? 0.5f : 1.0f;
        const float most = std::max(reach, least) + 0.5f;
        top = c.side == WaveSide::Down ? middle : std::floor(middle - most);
        bottom = c.side == WaveSide::Up ? middle : std::ceil(middle + most);
    }
    // The column at a pixel's centre, of `count`
    std::size_t columnAt(float x, std::size_t count) const noexcept
    {
        const float share = std::clamp((x - x0) / (x1 - x0), 0.0f, 1.0f);
        return std::min(static_cast<std::size_t>(share * static_cast<float>(count)), count - 1);
    }

    // How far from the line the columns `from` up to `to` can reach, their soft edge and the slope to the columns
    // beside them included: nothing is drawn beyond it
    float reachOf(std::span<const WaveBar> bars, std::size_t from, std::size_t to) const noexcept
    {
        std::uint8_t most = 0;
        for (std::size_t i = from > 0 ? from - 1 : 0; i < std::min(to + 1, bars.size()); ++i)
            most = std::max(most, bars[i].tall[0]);
        return std::max(static_cast<float>(most) * reach / 255.0f, least) + 0.5f;
    }

    // The slope a colour's edge takes across a column, from halfway to one neighbour to halfway to the other
    struct Edge
    {
        float low = 0, high = 0;
        // How much of a pixel `away` from the line it covers, 0 to 1
        float coverage(float away) const noexcept
        {
            return std::clamp(std::min((high + 0.5f - away) / (high - low + 1), 2 * high), 0.0f, 1.0f);
        }
        bool covers(float away) const noexcept { return away <= low - 0.5f; }
        bool misses(float away) const noexcept { return away >= high + 0.5f; }
    };
    Edge edge(std::span<const WaveBar> bars, std::size_t column, std::size_t colour) const noexcept
    {
        const auto tall = [&](std::size_t i) { return static_cast<float>(bars[i].tall[colour]) * reach / 255.0f; };
        const float at = tall(column), before = 0.5f * (at + tall(column > 0 ? column - 1 : 0)),
                    after = 0.5f * (at + tall(std::min(column + 1, bars.size() - 1)));
        const float floor = colour == 0 ? least : 0;
        return {std::max(std::min({at, before, after}), floor), std::max({at, before, after, floor})};
    }
};
} // namespace gui
