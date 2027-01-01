// A level as the knobs set it, in tenths of a dB, and its gain. A take's LEVEL and its stems' share it.
#pragma once

#include <cmath>

namespace engine
{
inline constexpr int kLevelOff = -400;  // the lowest step: silent
inline constexpr int kLevelMax10 = 60;  // the top of a take's LEVEL, +6 dB
inline constexpr int kStemLevelMax = 0; // the top of a stem's: as it was split

inline float levelGain(int tenths) noexcept
{
    return tenths <= kLevelOff ? 0.0f : std::pow(10.0f, static_cast<float>(tenths) / 200.0f);
}
} // namespace engine
