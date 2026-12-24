// SHIFT + HOT SLICE: another Regroove of a take, one row away from the one it has, so it stays the same loop.
// Plain code, tested on the host (tests/wear_test.cpp).
#pragma once

#include "engine/Groove.h"

#include <array>
#include <cstdint>

namespace app
{
// `roll` is any number, and picks which. At most two rows are on, so it never falls apart.
inline engine::Groove varied(engine::Groove g, std::uint32_t roll) noexcept
{
    using R = engine::GrooveRow;
    // Order and rolls change a loop the most and hurt it the least
    constexpr std::array<R, 8> kRows{R::Shuffle, R::Stutter, R::Shuffle, R::Mute,
                                     R::Stutter, R::Shuffle, R::Reverse, R::Stutter};
    const auto row = static_cast<std::size_t>(kRows[roll % kRows.size()]);
    const int was = g.pick[row];
    int pick = 1 + static_cast<int>(roll / kRows.size() % (was == 0 ? engine::kGroovePicks : engine::kGroovePicks - 1));
    if (was != 0 && pick >= was)
        ++pick;
    g.pick[row] = static_cast<std::uint8_t>(pick);
    int on = 0;
    for (std::size_t i = 0; i < g.pick.size(); ++i) // this one and one more
        if (i != row && g.pick[i] != 0 && ++on > 1)
            g.pick[i] = 0;
    return g;
}
} // namespace app
