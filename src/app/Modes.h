// Rephrase's two modes, picked with the SAMPLING key, plain code tested on the host (tests/modes_test.cpp).
//
// SAMPLING (recording): a page of its own with the input's last bars. The input monitor comes on, the knobs set INPUT,
// LENGTH, GRID and OFFSET, and an empty pad arms a take.
// PERFORMING: the layouts. The input monitor goes off, the knobs are for the selected take, and an empty pad does
// nothing.
// In both, SHIFT + an empty pad is a retro take, and SHIFT + SAMPLING switches the input monitor on its own.
#pragma once

#include "gui/screens/home/HomeView.h"

#include <algorithm>
#include <charconv>
#include <cstddef>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

namespace app
{
struct ModeState
{
    bool sampling = false; // off on the first run
    bool monitor = false;  // LINE IN in PHONES
};

// The SAMPLING key pressed: SHIFT switches the monitor alone. Else the mode changes and takes the monitor with it.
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

// What layout.conf keeps across runs: the layout, the input monitor and the sessions used last, the last one first.
// Rephrase starts performing, so the monitor SAMPLING turned on is not kept. Keys an older file still has are read by
// no one.
inline std::string keptText(gui::home::Layout layout, ModeState mode, const std::vector<int>& sessions)
{
    std::string used;
    for (const int n : sessions)
        used += (used.empty() ? "" : ",") + std::to_string(n);
    return std::string("view=") + gui::home::kLayoutNames[static_cast<std::size_t>(layout)] +
           "\ninput_monitor=" + (mode.monitor && ! mode.sampling ? "1" : "0") + "\nlast_session=" + used + "\n";
}
// The sessions of its last_session line, which held one number before v0.16.0
inline std::vector<int> keptSessions(std::string_view line)
{
    std::vector<int> out;
    while (! line.empty())
    {
        const auto one = line.substr(0, line.find(','));
        int n = 0;
        if (std::from_chars(one.data(), one.data() + one.size(), n).ec == std::errc{} && n > 0)
            out.push_back(n);
        line.remove_prefix(std::min(one.size() + 1, line.size()));
    }
    return out;
}
} // namespace app
