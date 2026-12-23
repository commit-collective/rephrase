// Rephrase's two modes, picked with LIVE SAMPLING, plain code tested on the host (tests/modes_test.cpp).
//
// SAMPLING (recording): the input monitor comes on, the knobs set INPUT, LENGTH, GRID and OFFSET, an empty pad arms a
// take, and the timeline gives the input's lane more room.
// PERFORMING: the input monitor goes off, the knobs are for the selected take, an empty pad does nothing, and the
// takes get the room.
// In both, SHIFT + an empty pad is a retro take, and SHIFT + LIVE SAMPLING switches the input monitor on its own.
#pragma once

#include <algorithm>
#include <array>
#include <string>
#include <string_view>

namespace app
{
enum class EmptyPad
{
    Nothing,
    Arm,
    Retro,
};

inline EmptyPad emptyPad(bool sampling, bool shift) noexcept
{
    return shift ? EmptyPad::Retro : sampling ? EmptyPad::Arm : EmptyPad::Nothing;
}

struct ModeState
{
    bool sampling = false; // off on the first run
    bool monitor = false;  // LINE IN in PHONES
};

// LIVE SAMPLING pressed: SHIFT switches the monitor alone. Else the mode changes and takes the monitor with it.
inline ModeState samplingPress(ModeState s, bool shift) noexcept
{
    if (shift)
        s.monitor = ! s.monitor;
    else
    {
        s.sampling = ! s.sampling;
        s.monitor = s.sampling;
    }
    return s;
}

// Each mode keeps its own layout: 0 A, 1 B, 2 C, 3 D. SAMPLING starts on A, performing on C.
struct ModeLayouts
{
    int sampling = 0, performing = 2;

    int of(bool inSampling) const noexcept { return inSampling ? sampling : performing; }
    void set(bool inSampling, int layout) noexcept { (inSampling ? sampling : performing) = layout; }
};

// A layout's letter, or -1 for none.
inline int layoutIndex(std::string_view name) noexcept
{
    if (name.size() != 1)
        return -1;
    const char c = static_cast<char>(name[0] | 0x20);
    return c >= 'a' && c <= 'd' ? c - 'a' : -1;
}

// The layouts kept in layout.conf, each -1 when missing. An older file kept one layout for both: it becomes the
// layout of the mode Rephrase starts in, and the other mode starts on its own default.
inline ModeLayouts keptLayouts(int sampling, int performing, int single, bool inSampling) noexcept
{
    ModeLayouts l;
    if (single >= 0)
        l.set(inSampling, single);
    if (sampling >= 0)
        l.sampling = sampling;
    if (performing >= 0)
        l.performing = performing;
    return l;
}

// What layout.conf keeps across runs: each mode's layout, the input monitor and the mode. The PHONES blend is not
// kept, so it starts in the middle on every run. Keys an older file still has are read by no one.
inline std::string keptText(const ModeLayouts& layouts, bool inputMonitor, bool sampling)
{
    const auto letter = [](int layout) { return std::string(1, static_cast<char>('A' + std::clamp(layout, 0, 3))); };
    return "layout_sampling=" + letter(layouts.sampling) + "\nlayout_performing=" + letter(layouts.performing) +
           "\ninput_monitor=" + (inputMonitor ? "1" : "0") + "\nsampling=" + (sampling ? "1" : "0") + "\n";
}

// The strip's eight lamps, from the bottom, showing the PHONES blend (0 MAIN to 127 the cue): none in the middle, a
// bar from the middle up toward the cue, or down toward MAIN, as far as the blend goes.
inline std::array<bool, 8> phonesStripLamps(int mix) noexcept
{
    std::array<bool, 8> lit{};
    const int v = std::clamp(mix, 0, 127);
    const int up = v > 64 ? ((v - 64) * 4 + 31) / 63 : 0;   // 0 to 4 lamps above the middle
    const int down = v < 64 ? ((64 - v) * 4 + 32) / 64 : 0; // 0 to 4 below
    for (int k = 0; k < up; ++k)
        lit[static_cast<std::size_t>(4 + k)] = true;
    for (int k = 0; k < down; ++k)
        lit[static_cast<std::size_t>(3 - k)] = true;
    return lit;
}
} // namespace app
