// Layout A's sequence (gui::home::SequenceView): how long all that is heard takes to come round, and where each take's
// loops start in it. It stands still while the playhead crosses it. Plain code, tested on the host
// (tests/sequence_test.cpp).
#pragma once

#include "app/PadPage.h"
#include "gui/screens/home/HomeView.h"

#include <cstdint>
#include <span>

namespace app
{
// The sequence's length in beats for loops of these: when they all start together again, in 4 bars at least and 16 at
// most, else the longest one's.
float sequenceBeats(std::span<const float> rounds);

struct SequenceClock
{
    bool beats = false; // the bars are known
    std::int64_t bar = 0;
    float phase = 0; // beats into the bar
    bool paused = false;
};
void fillSequence(gui::home::SequenceView& v, const gui::home::TakesView& takes, const PadPage& page,
                  const SequenceClock& clock);
} // namespace app
