// What CONTROLS shows in the settings: every page with the key that opens it, and the keys pressed together. Its first
// pages are the views, with a picture each. app/ControlsList.h has both lists. Where all of it stands is here once,
// for the screen and for a touch.
#pragma once

#include "gui/screens/home/HomeLayout.h"
#include "gui/screens/home/HomeView.h"

#include <algorithm>
#include <array>
#include <span>

namespace gui::settings
{
struct PageLink
{
    const char* name = "";
    const char* key = ""; // what opens it on the panel
};
struct Shortcut
{
    const char* group = "";
    std::array<const char*, 5> keys{}; // with "+" and "then" between them, null after the last
    const char* action = "";
};

struct ControlsView
{
    std::span<const PageLink> pages;
    std::span<const Shortcut> shortcuts;
};

inline constexpr float kControlsLeft = 182, kControlsW = home::kScreenRight - kControlsLeft;
inline constexpr float kListTop = 104, kListBottom = 396, kHeadH = 24, kShortcutH = 30;
inline constexpr float kActionLeft = 486;

inline home::Box tabBox(bool shortcuts) noexcept
{
    return {kControlsLeft + (shortcuts ? 308.0f : 0.0f), 58, 300, 40};
}
// The views, then the other pages in rows of three
inline home::Box pageBox(int page) noexcept
{
    if (page < home::kLayouts)
        return {kControlsLeft + static_cast<float>(page) * 154, 106, 146, 114};
    const int at = page - home::kLayouts, row = at / 3;
    return {kControlsLeft + static_cast<float>(at % 3) * 205.5f, 228 + static_cast<float>(row) * 58, 197, 50};
}
inline constexpr home::Box kShortcutsBox{kControlsLeft, kListTop, kControlsW, kListBottom - kListTop};

// The shortcuts on screen from `top` on: those that fit, under a head for each group, the first one's too. `each` gets
// a shortcut, whether a head goes over it, and its top. Returns the first one that did not fit.
template <typename Each> int eachShortcut(std::span<const Shortcut> list, int top, Each&& each)
{
    float y = kListTop;
    int i = top;
    for (; i < static_cast<int>(list.size()); ++i)
    {
        const auto at = static_cast<std::size_t>(i);
        const bool head = i == top || list[at].group != list[at - 1].group;
        const float bottom = y + (head ? kHeadH : 0) + kShortcutH;
        if (bottom > kListBottom)
            break;
        each(list[at], head, bottom - kShortcutH);
        y = bottom;
    }
    return i;
}
// How far the list scrolls: the first top that shows its end
inline int lastTop(std::span<const Shortcut> list)
{
    const int count = static_cast<int>(list.size());
    int top = 0;
    while (top < count && eachShortcut(list, top, [](const Shortcut&, bool, float) {}) < count)
        ++top;
    return top;
}
} // namespace gui::settings
