// What the settings page shows (app/SettingsPage fills it, SettingsScreen draws it): the groups, and the settings of
// the one in focus with their choices as buttons. Where all of it stands is here once, for the screen and for a touch.
#pragma once

#include "gui/screens/home/HomeLayout.h"
#include "gui/screens/settings/ControlsView.h"

#include <string>
#include <vector>

namespace gui::settings
{
struct SettingRow
{
    std::string label, value, description;
    std::vector<std::string> choices; // a button each. Empty for a value with a button on each side of it
    int chosen = -1;                  // of the choices, -1 when the file holds another value
    bool atStart = false;             // taken at the next start
    bool changed = false;             // changed since Rephrase started
};
struct SettingGroupView
{
    std::string name;
    int first = 0, count = 0; // its rows, or the places the knob has in CONTROLS
    bool readings = false;    // the system's readings stand under its rows
    bool controls = false;    // CONTROLS, which has no settings: its pages, then how far its shortcuts scroll
};

struct SettingsView
{
    std::vector<SettingRow> rows;
    std::vector<SettingGroupView> groups;
    ControlsView controls;
    int focus = 0;        // the row in focus. Its group is the one on screen
    bool editing = false; // the row in focus is being changed: its value shows what a push would keep
    std::string file;     // where the settings are kept
    std::string note;     // a saving error
};

inline int groupInFocus(const SettingsView& v) noexcept
{
    for (int i = 0; i < static_cast<int>(v.groups.size()); ++i)
        if (const auto& g = v.groups[static_cast<std::size_t>(i)]; v.focus >= g.first && v.focus < g.first + g.count)
            return i;
    return 0;
}

inline constexpr int kGroupRows = 6; // the most a group has
inline constexpr float kRowsTop = 58, kRowPitch = 56, kRowH = 52, kDetailTop = 401;
inline constexpr float kGroupPitch = 48, kGroupH = 44, kGroupW = 160, kRowsLeft = home::kScreenLeft + kGroupW + 12,
                       kChoicesLeft = 406;

inline home::Box groupBox(int group) noexcept
{
    return {home::kScreenLeft, kRowsTop + static_cast<float>(group) * kGroupPitch, kGroupW, kGroupH};
}
// A row by its place in its group
inline home::Box rowBox(int row) noexcept
{
    return {kRowsLeft, kRowsTop + static_cast<float>(row) * kRowPitch, home::kScreenRight - kRowsLeft, kRowH};
}
inline home::Box choiceBox(int row, int choice, int count) noexcept
{
    constexpr float kGap = 6;
    const home::Box r = rowBox(row);
    const float pitch = (home::kScreenRight - kGap - kChoicesLeft + kGap) / static_cast<float>(count);
    return {kChoicesLeft + static_cast<float>(choice) * pitch, r.y + 6, pitch - kGap, r.h - 12};
}
// The buttons on the sides of a value without choices: one step down, one step up
inline home::Box stepBox(int row, bool up) noexcept
{
    const home::Box all = choiceBox(row, 0, 1);
    constexpr float kW = 56;
    return {up ? all.x + all.w - kW : all.x, all.y, kW, all.h};
}

// What is at a touch: a group, a row and maybe a choice of it or a step, or a place of CONTROLS
struct SettingsHit
{
    int group = -1;
    int row = -1; // in the view's rows
    int choice = -1;
    int step = 0;
    int place = -1;    // the focus a page or a tab of CONTROLS stands for
    bool page = false; // it is a page
    bool list = false; // the shortcuts, to scroll
};
inline SettingsHit controlsAt(const ControlsView& c, const SettingGroupView& g, bool shortcuts, int x, int y) noexcept
{
    SettingsHit hit;
    const int pages = static_cast<int>(c.pages.size());
    if (tabBox(false).holds(x, y))
        hit.place = g.first;
    else if (tabBox(true).holds(x, y))
        hit.place = g.first + pages;
    else if (shortcuts)
        hit.list = kShortcutsBox.holds(x, y);
    else
        for (int i = 0; i < pages; ++i)
            if (pageBox(i).holds(x, y))
            {
                hit.place = g.first + i;
                hit.page = true;
            }
    return hit;
}
inline SettingsHit settingsAt(const SettingsView& v, int x, int y) noexcept
{
    SettingsHit hit;
    for (int i = 0; i < static_cast<int>(v.groups.size()); ++i)
        if (groupBox(i).holds(x, y))
        {
            hit.group = i;
            return hit;
        }
    if (v.groups.empty())
        return hit;
    const auto& g = v.groups[static_cast<std::size_t>(groupInFocus(v))];
    if (g.controls)
        return controlsAt(v.controls, g, v.focus - g.first >= static_cast<int>(v.controls.pages.size()), x, y);
    for (int i = 0; i < g.count; ++i)
    {
        if (! rowBox(i).holds(x, y))
            continue;
        hit.row = g.first + i;
        const int choices = static_cast<int>(v.rows[static_cast<std::size_t>(hit.row)].choices.size());
        for (int c = 0; c < choices; ++c)
            if (choiceBox(i, c, choices).holds(x, y))
                hit.choice = c;
        if (choices == 0)
            hit.step = stepBox(i, false).holds(x, y) ? -1 : stepBox(i, true).holds(x, y) ? 1 : 0;
    }
    return hit;
}
} // namespace gui::settings
