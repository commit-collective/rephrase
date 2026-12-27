// Where MAIN is in its round of beats, and when it is heard there: the audio thread says it each period, and what
// follows MAIN in time (midi/SyncOut) works out the beats after it.
#pragma once

#include <cstdint>

namespace base
{
inline constexpr int kRoundBeats = 16; // MAIN counts its beats in rounds of this many

struct BeatPoint
{
    std::int64_t atNs = 0; // the monotonic time the place is heard at
    double beat = 0;       // the place in the round, 0 to kRoundBeats
    double nsPerBeat = 0;  // 0 before the first beat of a deck or of the own clock
    bool playing = false;  // a take plays on MAIN
};
} // namespace base
