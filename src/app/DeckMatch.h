// Which deck LINE IN plays, by comparing its last seconds with the decks' waveforms, for a take read from the player
// (app/TrackReader.h). Plain code tested on the host (tests/deck_match_test.cpp).
#pragma once

#include "app/Timeline.h"

#include <array>

namespace app
{
class DeckMatch
{
public:
    static constexpr double kEveryMs = 250; // how often it looks
    static constexpr double kSpanMs = 4000; // how much of LINE IN it compares

    // Compares when it is time to. A deck counts while it plays and its track's colour waveform is there.
    void look(double nowMs, const WaveHistory& lineIn, const std::array<DeckClock, 4>& decks);
    // The deck heard the most, 1 to 4, or 0 when LINE IN is silent or no deck fits it
    int deck() const noexcept { return deck_; }

    // How much of LINE IN's power each deck makes up, 0 to 1
    static std::array<double, 4> shares(const WaveHistory& lineIn, const std::array<DeckClock, 4>& decks);

private:
    double lookedMs_ = -1;
    int deck_ = 0, next_ = 0, times_ = 0; // `next_` took the lead `times_` looks ago
};
} // namespace app
