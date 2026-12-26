// A waveform's column and the line where now is, as every page of HOME draws them.
#pragma once

#include "gui/render/DrawList.h"
#include "gui/theme/Theme.h"

#include <algorithm>
#include <cstdint>

namespace gui::home
{
// Which side of a box's centre line a waveform takes: both, mirrored, or one of them. Where a deck's track and LINE IN
// share a box, the track is above the line and LINE IN below: what the deck plays over what came in.
enum class Half : std::uint8_t
{
    Both,
    Up,
    Down,
};

inline void waveColumn(DrawList& dl, float x, const RectF& r, float level, Half half, std::uint32_t ink)
{
    const float mid = r.y + r.h * 0.5f;
    const float h = std::max(level * r.h * 0.45f, 0.5f);
    switch (half)
    {
    case Half::Both:
        dl.fill({x, mid - h, 1, 2 * h}, ink);
        break;
    case Half::Up:
        dl.fill({x, mid - h, 1, h}, ink);
        break;
    case Half::Down:
        dl.fill({x, mid, 1, h}, ink);
        break;
    }
}

inline void playhead(DrawList& dl, float x, float top, float bottom, std::uint32_t ink)
{
    dl.fill({x - 1, top, 2, bottom - top}, ink);
    dl.fill({x - 4, top, 8, 3}, ink);
}
} // namespace gui::home
