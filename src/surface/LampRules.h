// The panel's lamps (ported from v1 io/controllers/LampRules): the lamp states (off, on, dim, faint, blink 2 Hz / 6 Hz,
// flash, pulse), the fixed signal colours and the brightness preference. The app fills a LampFrame once per UI frame,
// and apply() resolves every lamp at `nowMs` and stages it on the hal::Panel.
//
// Device-independent and allocation-free. resolve() is a few multiplies per lamp. Message thread.
#pragma once

#include "hal/Controls.h"

#include <array>
#include <cstdint>

namespace hal
{
class Panel;
}

namespace surface
{
// Level: a steady `level`. Pulse: breathes between `level` and full over kPulseMs, in phase for every lamp.
enum class LampMode : std::uint8_t
{
    Off,
    On,
    Dim,
    BlinkSlow,
    BlinkFast,
    Flash,
    Faint,
    Level,
    Pulse
};

struct LampState
{
    LampMode mode = LampMode::Off;
    std::uint32_t rgb = 0xFFFFFF;   // 0xRRGGBB (mono lamps: any non-zero colour = lit)
    double sinceMs = 0;             // flash start, blink phase origin
    std::uint8_t level = 255;       // Level: the level. Pulse: the lowest level. Flash: the level it settles at
    LampMode settle = LampMode::On; // Flash: the state it fades back to
    std::uint32_t offRgb = 0;       // BlinkSlow, BlinkFast: the colour of the dark half, dim, 0 for off
    bool operator==(const LampState&) const noexcept = default;
};

struct LampOutput
{
    std::uint32_t rgb = 0;
    std::uint8_t level = 0; // 0 = off … 255 = full
};

// PAD BRIGHTNESS, in the order of the setting's choices
enum class LampBrightness : std::uint8_t
{
    Normal,
    Dimmed1,
    Dimmed2,
    Dimmed3
};

namespace lampcolour // fixed signal colours
{
inline constexpr std::uint32_t white = 0xFFFFFF, blue = 0x2050FF, red = 0xFF1E28, green = 0x28F03C, amber = 0xFFB020,
                               violet = 0x9040FF;
inline constexpr std::uint32_t idle = blue; // a take stopped, a snapshot stored: white is kept for what stands out
} // namespace lampcolour

inline constexpr double kBlinkSlowHz = 2.0, kBlinkFastHz = 6.0;
inline constexpr double kFlashMs = 1000.0;         // a flash is back to its base colour in about 1 s
inline constexpr double kPulseMs = 1500.0;         // one breath of a pulsing lamp
inline constexpr std::uint8_t kDimLevel = 45;      // "dim" of a colour
inline constexpr std::uint8_t kDimWhiteLevel = 17; // "dim" of white, which looks far brighter than a colour
inline constexpr std::uint8_t kFaintLevel = 6;     // the smallest light that still shows

LampOutput resolve(const LampState&, double nowMs, LampBrightness = LampBrightness::Normal) noexcept;

// One state per control (only controls with a lamp are sent).
struct LampFrame
{
    std::array<LampState, hal::kControlCount> lamps{};
    LampState& operator[](hal::Control c) noexcept { return lamps[static_cast<std::size_t>(c)]; }
    const LampState& operator[](hal::Control c) const noexcept { return lamps[static_cast<std::size_t>(c)]; }
};

// Resolves every lamp control and stages it on the panel, then commitLamps().
void apply(const LampFrame&, double nowMs, LampBrightness, hal::Panel&);
} // namespace surface
