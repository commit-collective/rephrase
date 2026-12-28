// What a pad of the stem page does to the takes: one stem of each type plays on MAIN at a time. A stem turned on comes
// out of the other takes on MAIN unless it is added to them, and a take that is not there comes in with that stem
// alone. Plain code, tested on the host (tests/stem_swap_test.cpp).
#pragma once

#include "engine/Scheduler.h"
#include "engine/Stems.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>

namespace app
{
// The pads' takes, one bit each in the masks
struct StemPads
{
    std::array<engine::StemMask, engine::kTakes> on{}; // the stems each take plays
    std::uint32_t split = 0;                           // the others only play whole
    std::uint32_t main = 0;                            // on MAIN, or on their way there
    std::uint32_t heard = 0;                           // on MAIN already
    bool operator==(const StemPads&) const = default;
};

enum class StemPress
{
    Swap, // the other takes on MAIN drop the stem
    Add,  // they keep theirs
};

// The pads once `stem` of the split take `slot` is pressed
inline StemPads pressStem(StemPads pads, int slot, engine::Stem stem, StemPress how) noexcept
{
    const std::uint32_t take = 1u << slot;
    const engine::StemMask bit = engine::stemBit(stem);
    auto& mine = pads.on[static_cast<std::size_t>(slot)];
    const bool joins = (pads.main & take) == 0;
    mine = joins ? bit : static_cast<engine::StemMask>(mine ^ bit);
    pads.main |= take;
    if (mine == 0 && (pads.heard & take) == 0)
        pads.main &= ~take; // its launch is called off
    if ((mine & bit) == 0 || how == StemPress::Add)
        return pads;
    for (std::size_t i = 0; i < pads.on.size(); ++i)
        if (static_cast<int>(i) != slot && (pads.main & pads.split & (1u << i)) != 0)
            pads.on[i] = static_cast<engine::StemMask>(pads.on[i] & ~bit);
    return pads;
}

// Another mix of the split takes on MAIN: each stem from one of them, and every take keeps at least one. A take alone
// loses some of its stems. `roll` is any number, and picks which.
inline StemPads mixStems(StemPads pads, std::uint32_t roll) noexcept
{
    std::array<std::size_t, engine::kTakes> takes{};
    std::uint32_t count = 0;
    for (std::size_t i = 0; i < pads.on.size(); ++i)
        if ((pads.main & pads.split & (1u << i)) != 0)
            takes[count++] = i;
    if (count == 0)
        return pads;
    const auto next = [&roll](std::uint32_t below)
    {
        roll = roll * 1664525u + 1013904223u;
        return (roll >> 16) % below;
    };
    const StemPads was = pads;
    for (int tries = 0; tries < 16 && pads == was; ++tries) // not the mix that plays
    {
        if (count == 1)
        {
            pads.on[takes[0]] = static_cast<engine::StemMask>(1 + next(engine::kAllStems - 1)); // never all
            continue;
        }
        for (std::uint32_t t = 0; t < count; ++t)
            pads.on[takes[t]] = 0;
        std::array<std::uint32_t, engine::kStems> stems{};
        for (std::uint32_t s = 0; s < stems.size(); ++s)
        {
            const std::uint32_t at = next(s + 1);
            stems[s] = stems[at];
            stems[at] = s;
        }
        const std::uint32_t first = next(count); // more takes than stems: not always the same ones that share
        for (std::uint32_t n = 0; n < std::max(count, static_cast<std::uint32_t>(stems.size())); ++n)
        {
            const std::uint32_t t = n < count ? (first + n) % count : next(count);
            auto& on = pads.on[takes[t]];
            on = static_cast<engine::StemMask>(on | (1u << stems[n % stems.size()]));
        }
    }
    return pads;
}
} // namespace app
