// What the settings page shows (app/SettingsPage fills it, SettingsScreen draws it): a row per setting, the one in
// focus and whether it is being changed, the first one on screen, and where the settings are kept.
#pragma once

#include <string>
#include <vector>

namespace gui::settings
{
struct SettingRow
{
    std::string label, value, description;
    bool atStart = false; // taken at the next start
    bool changed = false; // changed since Rephrase started
};

struct SettingsView
{
    std::vector<SettingRow> rows;
    int focus = 0, top = 0; // the row in focus, the first row on screen
    bool editing = false;   // the row in focus is being changed: its value shows what a push would keep
    std::string file;       // where the settings are kept
    std::string note;       // a saving error
};

// The rows: under the header, kVisibleRows of them, then what the row in focus does, then the help line.
inline constexpr float kRowsTop = 60, kRowH = 32, kRowsLeft = 40, kRowsRight = 760, kDetailY = 404;
inline constexpr int kVisibleRows = 10;
} // namespace gui::settings
