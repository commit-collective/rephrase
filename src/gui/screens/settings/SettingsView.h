// What the settings page shows (app/SettingsPage fills it, SettingsScreen draws it): a row per setting, the one in
// focus, the first one on screen, and where the settings are kept.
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
    std::string file;       // where the settings are kept
    std::string note;       // a saving error
};

// The rows: under the header, kVisibleRows of them, then the help line.
inline constexpr float kRowsTop = 62, kRowH = 46, kRowsLeft = 40, kRowsRight = 760;
inline constexpr int kVisibleRows = 8;

// The row under a touch, or -1.
inline int rowAt(const SettingsView& v, int x, int y) noexcept
{
    const auto fx = static_cast<float>(x), fy = static_cast<float>(y);
    if (fx < kRowsLeft || fx >= kRowsRight || fy < kRowsTop || fy >= kRowsTop + kVisibleRows * kRowH)
        return -1;
    const int row = v.top + static_cast<int>((fy - kRowsTop) / kRowH);
    return row < static_cast<int>(v.rows.size()) ? row : -1;
}
// Whether a touch falls on a row's value, the right part: touching it there changes the value.
inline bool onValue(int x) noexcept { return static_cast<float>(x) >= kRowsRight - 260; }
} // namespace gui::settings
