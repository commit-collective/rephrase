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

// LINE IN's waveform: the last kWaveColumns columns, each the lowest and highest sample of 10 ms, left and right.
// A ring: `next` is where the next column goes, so it is also the oldest.
inline constexpr int kWaveColumns = 400;

struct Wave
{
    struct Column
    {
        float lo = 0, hi = 0;
    };
    std::array<std::array<Column, kWaveColumns>, 2> columns {};
    int next = 0;
};

struct HomeView
{
    std::string_view name, version;
    bool lineIn = false;               // the device opened LINE IN
    std::array<Level, 2> lineInLevel;  // left, right
    Wave wave;                         // LINE IN's last 4 seconds
    std::string status;                // the unit and the renderer: "DJS-1000 · GLES2"
    std::string note;                  // a message for the DJ, shown in the status row until replaced
};
} // namespace gui::home
