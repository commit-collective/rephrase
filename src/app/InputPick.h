// INPUT's rules, plain code tested on the host (tests/input_pick_test.cpp): knob 1's steps, and what MASTER tells the
// MIDI mapping when it follows a new tempo master.
#pragma once

#include "engine/Scheduler.h"
#include "gui/screens/home/HomeView.h"

#include <algorithm>

namespace app
{
// What knob 1 picks: MASTER (0), decks 1 to 4, then LINE IN, LIBRARY, MAIN and the takes' sounds 1 to 16 (HomeView.h).
// Below deck 1 it goes back to MASTER. From MASTER, a turn up takes the deck MASTER follows (else deck 1) and a turn
// down stays in MASTER. From a player past 4, picked with SELECT, a turn takes the deck MASTER follows.
inline int knobInput(int picked, int followed, int steps) noexcept
{
    using gui::home::kInputLine;
    // Places along the knob: MASTER, decks, LINE IN, LIBRARY, MAIN, takes
    constexpr int kDecks = 4, kLast = kDecks + 3 + engine::kTakes;
    const bool pastDecks = ! gui::home::deckInput(picked);
    if ((picked < 1 || picked > kDecks) && ! pastDecks)
        return picked == 0 && steps < 0 ? 0 : followed >= 1 && followed <= kDecks ? followed : 1;
    const int at = std::clamp((pastDecks ? picked - kInputLine + kDecks + 1 : picked) + steps, 0, kLast);
    return at <= kDecks ? at : at - kDecks - 1 + kInputLine;
}

// In MASTER, input.select fires with the master each time a deck of 1 to 4 becomes the master, and once on entering
// MASTER. A master that goes and comes back, or a status sent again, does not fire it again.
struct AutoSelect
{
    int sent = 0; // the deck input.select last fired with in MASTER

    void enter() noexcept { sent = 0; }
    // The deck to fire input.select with now, or 0.
    int follow(int master) noexcept
    {
        if (master < 1 || master > 4 || master == sent)
            return 0;
        sent = master;
        return master;
    }
};
} // namespace app
