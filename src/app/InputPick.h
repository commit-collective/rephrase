// INPUT's rules, plain code tested on the host (tests/input_pick_test.cpp): knob 1's steps, and what MASTER tells the
// MIDI mapping when it follows a new tempo master.
#pragma once

#include <algorithm>

namespace app
{
// The deck knob 1 picks, 1 to 4, or 0 for MASTER. Below deck 1 it goes back to MASTER. From MASTER, a turn up takes
// the deck MASTER follows (else deck 1) and a turn down stays in MASTER. From a player past 4, picked with SELECT, a turn
// takes the deck MASTER follows.
inline int knobInput(int picked, int followed, int steps) noexcept
{
    if (picked >= 1 && picked <= 4)
        return picked + steps < 1 ? 0 : std::min(picked + steps, 4);
    if (picked == 0 && steps < 0)
        return 0;
    return followed >= 1 && followed <= 4 ? followed : 1;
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
