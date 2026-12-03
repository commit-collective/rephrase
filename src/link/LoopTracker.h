// Finds a player's loop from the beat in the track its statuses give, for the players that do not say where their
// loop is (all but the CDJ-3000).
//
// Adapted from follow_loop() in runtime/prolink.c of djs1000-mods, Copyright (c) 2026 The djs1000-mods authors,
// MIT OR Apache-2.0, used here under the MIT licence (licenses/djs1000-mods-MIT.txt).
//
// A playing player's beat only goes up, but in a loop it goes back to the loop's first beat each time round. Going back
// by 3, 7, 15 or 31 beats (a loop of 4, 8, 16 or 32) is taken as a loop at once. Any other length, 2 beats too since a
// jog turned back goes back by one, needs two rounds over the same beats. A loop whose end is just after a beat shows
// that beat for a moment each round, so a loop of 4, 8, 16 or 32 and one beat counts as that loop. It ends when the
// player goes past it or jumps elsewhere. A loop of a beat or less never goes back by a beat and is not found.
#pragma once

#include <cstdint>

namespace prolink
{
class LoopTracker
{
public:
    static constexpr std::uint32_t kLongest = 32; // beats

    // A status's beat (from 1) while the player plays a track. forget() otherwise.
    void beat(std::uint32_t beat) noexcept;
    void forget() noexcept { *this = {}; }

    std::uint32_t first() const noexcept { return first_; }   // the loop's first beat
    std::uint32_t length() const noexcept { return length_; } // in beats, 0 for no loop found

private:
    std::uint32_t last_ = 0;              // the last beat seen, 0 for none
    std::uint32_t lo_ = 0, hi_ = 0;       // the beats seen since it last went back
    std::uint32_t candLo_ = 0, candHi_ = 0; // the round before: the same twice is a loop
    std::uint32_t first_ = 0, length_ = 0;
};
} // namespace prolink
