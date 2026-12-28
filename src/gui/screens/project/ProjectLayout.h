// Where the PROJECT page's sessions and buttons stand: ProjectScreen draws them there, and a touch is looked up there.
#pragma once

#include "gui/screens/home/HomeLayout.h"
#include "gui/screens/project/ProjectView.h"

#include <algorithm>

namespace gui::project
{
inline constexpr float kListTop = 96, kListX = 210, kListW = 566, kRowH = 48, kRowPitch = 52;
inline constexpr int kVisibleRows = 5;

inline constexpr home::Box rowBox(int shown) noexcept // from the first on screen
{
    return {kListX, kListTop + static_cast<float>(shown) * kRowPitch, kListW, kRowH};
}
// Scrolls for the focus to stay on screen
inline void keepFocusShown(ProjectView& v) noexcept
{
    const int last = std::max(static_cast<int>(v.sessions.size()) - kVisibleRows, 0);
    v.top = std::clamp(v.top, 0, last);
    if (v.focus >= 0)
        v.top = std::clamp(v.top, std::max(0, v.focus - kVisibleRows + 1), v.focus);
}
// The session at a touch, -1 for none
inline int rowAt(const ProjectView& v, int x, int y) noexcept
{
    for (int i = 0; i < std::min(kVisibleRows, static_cast<int>(v.sessions.size()) - v.top); ++i)
        if (rowBox(i).holds(x, y))
            return v.top + i;
    return -1;
}

inline constexpr home::Box keyBox(Key key) noexcept
{
    const int i = static_cast<int>(key);
    if (i < 3)
        return {home::kScreenLeft, kListTop + static_cast<float>(i) * 107, 186, 100};
    return {kListX + static_cast<float>(i - 3) * 196, 362, 188, 48};
}
inline Key keyAt(int x, int y) noexcept
{
    for (int i = 0; i < kKeys; ++i)
        if (keyBox(static_cast<Key>(i)).holds(x, y))
            return static_cast<Key>(i);
    return Key::None;
}
} // namespace gui::project
