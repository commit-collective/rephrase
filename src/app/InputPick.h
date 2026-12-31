// INPUT's rules, plain code tested on the host (tests/input_pick_test.cpp): knob 1's steps, and what MASTER tells the
// MIDI mapping when it follows a new tempo master.
#pragma once

#include "engine/Scheduler.h"
#include "gui/screens/home/HomeView.h"

#include <algorithm>

namespace app
{
// What knob 1 picks: MASTER (0), decks 1 to 4, then LIBRARY, MAIN and the takes' sounds 1 to 16 (HomeView.h).
// Below deck 1 it goes back to MASTER. From MASTER, a turn up takes the deck MASTER follows (else deck 1) and a turn
// down stays in MASTER. From a player past 4, picked with SELECT, a turn takes the deck MASTER follows.
// `direct`: takes are read from the players, and MASTER is the deck LINE IN plays. The decks are not on the knob then.
inline int knobInput(int picked, int followed, int steps, bool direct = false) noexcept
{
    using gui::home::kInputLibrary;
    constexpr int kDecks = 4,
                  kLast = kDecks + 2 + engine::kTakes; // places along the knob: MASTER, decks, LIBRARY, MAIN, takes
    const bool internal = gui::home::internalInput(picked);
    if (direct)
    {
        const int place = std::clamp((internal ? picked - kInputLibrary + 1 : 0) + steps, 0, kLast - kDecks);
        return place == 0 ? 0 : place - 1 + kInputLibrary;
    }
    if ((picked < 1 || picked > kDecks) && ! internal)
        return picked == 0 && steps < 0 ? 0 : followed >= 1 && followed <= kDecks ? followed : 1;
    const int at = std::clamp((internal ? picked - kInputLibrary + kDecks + 1 : picked) + steps, 0, kLast);
    return at <= kDecks ? at : at - kDecks - 1 + kInputLibrary;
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
