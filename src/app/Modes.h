// Rephrase's two modes, picked with LIVE SAMPLING, plain code tested on the host (tests/modes_test.cpp).
//
// SAMPLING (recording): a page of its own with the input's last bars. The input monitor comes on, the knobs set INPUT,
// LENGTH, GRID and OFFSET, and an empty pad arms a take.
// PERFORMING: the layouts. The input monitor goes off, the knobs are for the selected take, and an empty pad does
// nothing.
// In both, SHIFT + an empty pad is a retro take, and SHIFT + LIVE SAMPLING switches the input monitor on its own.
#pragma once

#include "gui/screens/home/HomeView.h"

#include <cstddef>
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

// A layout by its letter, as layout.conf and rephrase.conf keep it, or the pads when it names none
inline gui::home::Layout layoutNamed(std::string_view name) noexcept
{
    for (int i = 0; i < gui::home::kLayouts; ++i)
        if (name == gui::home::kLayoutNames[i])
            return static_cast<gui::home::Layout>(i);
    return gui::home::Layout::Pads;
}

// The start screen: shown at the start and on a new session, until there is a take or a view is picked. Emptying the
// pads does not bring it back.
class StartScreen
{
public:
    bool shown() const noexcept { return shown_; }
    void ask() noexcept { asked_ = true; } // a new session: shown once its pads are empty
    void leave() noexcept { shown_ = asked_ = false; }
    void follow(bool empty) noexcept
    {
        shown_ = empty && (shown_ || asked_);
        asked_ = asked_ && ! empty;
    }

private:
    bool shown_ = true, asked_ = false;
};

// What layout.conf keeps across runs: the layout and the input monitor. Rephrase starts performing, so the monitor
// SAMPLING turned on is not kept. Keys an older file still has are read by no one.
inline std::string keptText(gui::home::Layout layout, ModeState mode)
{
    return std::string("view=") + gui::home::kLayoutNames[static_cast<std::size_t>(layout)] +
           "\ninput_monitor=" + (mode.monitor && ! mode.sampling ? "1" : "0") + "\n";
}
} // namespace app
