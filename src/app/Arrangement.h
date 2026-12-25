// The arrangement: what the pads did over time, to be played again. A list of changes, each a pad as it is from its
// beat on: which take, on MAIN or not, and its knobs. A launch, a snapshot, a mute and a knob turned are all the same
// change of a pad. Plain code, tested on the host (tests/arranger_test.cpp).
#pragma once

#include "app/PadTake.h"

#include <cstddef>
#include <vector>

namespace app
{
inline constexpr std::size_t kArrangementEvents = 4000; // the most it holds

struct Arrangement
{
    struct Event
    {
        double beat = 0; // from the arrangement's first bar
        int pad = 0;     // 0 to 15
        int take = 0;    // of `takes`
        bool on = false; // on MAIN
        engine::TakeControls controls{};
        int countBeats = 0;  // as PadTake's
        bool launch = false; // it changes the take or whether it is on MAIN, so it falls on a beat. Set by tidy().
        bool restart =
            false; // its take on MAIN starts again from its top, as a snapshot has it. Then `launch` is set too
        bool operator==(const Event&) const = default;
    };
    std::vector<PadTake> takes; // each once, its knobs in the events
    std::vector<Event> events;  // by beat, once tidy
    double beats = 0;           // its length, whole bars
    bool loop = false;

    // A pad's take with its knobs from an event on
    PadTake padOf(const Event& e) const;
    // The events in order, one a pad on a beat, the last given. A pad never on MAIN is left out, one that comes later
    // is there from the first beat, off, and a take no event has is gone.
    void tidy();
};
} // namespace app
