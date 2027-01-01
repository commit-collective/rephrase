// Where the LIBRARY page has its rows, for the drawing and the touches
#pragma once

#include "gui/screens/home/HomeLayout.h"
#include "gui/screens/library/LibraryView.h"

#include <algorithm>

namespace gui::library
{
inline constexpr float kListTop = 96, kRowH = 48, kRowPitch = 52;
inline constexpr float kSideW = 232, kListX = 256, kListW = 510;
inline constexpr int kVisibleRows = 6;
inline constexpr float kListH = (kVisibleRows - 1) * kRowPitch + kRowH;

inline constexpr home::Box sideBox(int shown) noexcept // from the first on screen
{
    return {home::kScreenLeft, kListTop + static_cast<float>(shown) * kRowPitch, kSideW, kRowH};
}
inline constexpr home::Box trackBox(int shown) noexcept
{
    return {kListX, kListTop + static_cast<float>(shown) * kRowPitch, kListW, kRowH};
}
// The bar at the right of the tracks, wider to the finger than it is drawn
inline constexpr home::Box kBar{home::kScreenRight - 4, kListTop, 4, kListH};
inline constexpr home::Box kBarTouch{kListX + kListW, kListTop, 800 - kListX - kListW, kListH};

// The first row on screen that keeps `focus` in sight, moving as little as it can from `top`
inline constexpr int topFor(int top, int focus, int count) noexcept
{
    top = std::clamp(top, 0, std::max(count - kVisibleRows, 0));
    return focus < 0 ? top : std::clamp(top, std::max(0, focus - kVisibleRows + 1), focus);
}
// The row touched, of all, or -1
inline int sideAt(const LibraryView& v, int x, int y) noexcept
{
    for (int i = 0; i < std::min(kVisibleRows, v.sideCount - v.sideTop); ++i)
        if (sideBox(i).holds(x, y))
            return v.sideTop + i;
    return -1;
}
inline int trackAt(const LibraryView& v, int x, int y) noexcept
{
    for (int i = 0; i < std::min(kVisibleRows, v.count - v.top); ++i)
        if (trackBox(i).holds(x, y))
            return v.top + i;
    return -1;
}
// The track the bar was touched for, or -1
inline int barAt(const LibraryView& v, int x, int y) noexcept
{
    if (v.count <= kVisibleRows || ! kBarTouch.holds(x, y))
        return -1;
    const float share = (static_cast<float>(y) - kBar.y) / kBar.h;
    return std::clamp(static_cast<int>(share * static_cast<float>(v.count)), 0, v.count - 1);
}
} // namespace gui::library
