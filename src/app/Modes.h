// Rephrase's two modes, picked with LIVE SAMPLING, plain code tested on the host (tests/modes_test.cpp).
//
// SAMPLING (recording): the input monitor comes on, the knobs set INPUT, LENGTH, GRID and OFFSET, an empty pad arms a
// take, and the timeline gives the input's lane more room.
// PERFORMING: the input monitor goes off, the knobs are for the selected take, an empty pad does nothing, and the
// takes get the room.
// In both, SHIFT + an empty pad is a retro take, and SHIFT + LIVE SAMPLING switches the input monitor on its own.
#pragma once

#include <algorithm>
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

// Each mode keeps its own layout: 0 A, 1 B, 2 C. SAMPLING starts on A, performing on C.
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
    return c >= 'a' && c <= 'c' ? c - 'a' : -1;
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
// OFFSET, knob 4 while SAMPLING: 5 ms a click, 1 ms with SHIFT, kept within `limit`
inline int stepOffset(int ms, int steps, bool fine, int limit) noexcept
{
    return std::clamp(ms + steps * (fine ? 1 : 5), -limit, limit);
}
} // namespace app
