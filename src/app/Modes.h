// Rephrase's two modes, picked with LIVE SAMPLING, plain code tested on the host (tests/modes_test.cpp).
//
// SAMPLING (recording): the input monitor comes on, the knobs set INPUT, LENGTH, GRID and OFFSET, an empty pad arms a
// take, and the timeline gives the input's lane more room.
// PERFORMING: the input monitor goes off, the knobs are for the selected take, an empty pad does nothing, and the
// takes get the room.
// In both, SHIFT + an empty pad is a retro take, and SHIFT + LIVE SAMPLING switches the input monitor on its own.
#pragma once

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
} // namespace app
