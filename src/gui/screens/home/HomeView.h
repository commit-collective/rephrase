// What the home screen shows: the app's name and version, the LINE IN meter and the status row. The app fills it once
// per frame (app/Home), and the screen reads only this.
#pragma once

#include <array>
#include <string>
#include <string_view>

namespace gui::home
{
inline constexpr float kSilentDb = -120.0f; // below the meter's range

struct Level
{
    float db = kSilentDb;     // the meter's level (instant attack, token release)
    float peakDb = kSilentDb; // the held peak
};

struct HomeView
{
    std::string_view name, version;
    bool lineIn = false;               // the device opened LINE IN
    std::array<Level, 2> lineInLevel;  // left, right
    std::string status;                // the unit and the renderer: "DJS-1000 · GLES2"
    std::string note;                  // a message for the DJ, shown in the status row until replaced
};
} // namespace gui::home
