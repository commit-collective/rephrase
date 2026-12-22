// HOT SLICE's variations: the grid of four rows of four, as on the pads, and the strip SLICE has too: the names of the
// rows that are on, REGROOVE and KEEP. The rows' names and colours are here once, for the screen and the pads' lamps.
#pragma once

#include "gui/core/Widget.h"
#include "gui/render/DrawList.h"
#include "gui/screens/home/HomeView.h"

#include <array>
#include <cstdint>

namespace gui::home
{
struct GrooveRowLook
{
    const char* name;
    std::uint32_t rgb;
};
inline constexpr std::array<GrooveRowLook, kGrooveRows> kGrooveLook{{
    {"SHUFFLE", 0x20C8FF},
    {"STUTTER", 0xFFA020},
    {"SPACE", 0xB040FF},
    {"REVERSE", 0xFF3060},
}};
// How brightly a variation that is off shows, from subtle to wild: its lamp, 0 to 255, and its cell on the screen. The
// panel has 74 steps of light, so a lamp much under 28 loses its colour and looks white.
inline constexpr std::array<std::uint8_t, kGroovePicks> kGrooveLamp{28, 55, 95, 160};
inline constexpr std::array<float, kGroovePicks> kGrooveCell{0.14f, 0.24f, 0.36f, 0.5f};

// Whether the grid shows in the place of the takes: not while SHIFT or the browse knob picks another take
inline bool grooveShown(const HomeView& view) noexcept
{
    return view.takePage == TakePage::Groove && view.groove.pads && view.takes.browseTake < 0;
}
void grooveGrid(DrawList& dl, const HomeView& view, const UiContext& ctx);
// Under the waveform
void grooveStrip(DrawList& dl, const HomeView& view, const UiContext& ctx);
} // namespace gui::home
