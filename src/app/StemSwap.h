// What a pad of the stem page does to the takes: one stem of each type plays on MAIN at a time. A stem turned on comes
// out of the other takes on MAIN, and a take that is not there comes in with that stem alone. Plain code, tested on
// the host (tests/stem_swap_test.cpp).
#pragma once

#include "engine/Scheduler.h"
#include "engine/Stems.h"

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

// The pads once `stem` of the split take `slot` is pressed. `alone`: only this take changes, and nothing launches.
inline StemPads pressStem(StemPads pads, int slot, engine::Stem stem, bool alone) noexcept
{
    const std::uint32_t take = 1u << slot;
    const engine::StemMask bit = engine::stemBit(stem);
    auto& mine = pads.on[static_cast<std::size_t>(slot)];
    const bool joins = ! alone && (pads.main & take) == 0;
    mine = joins ? bit : static_cast<engine::StemMask>(mine ^ bit);
    if (alone)
        return pads;
    pads.main |= take;
    if (mine == 0 && (pads.heard & take) == 0)
        pads.main &= ~take; // its launch is called off
    if ((mine & bit) == 0)
        return pads;
    for (std::size_t i = 0; i < pads.on.size(); ++i)
        if (static_cast<int>(i) != slot && (pads.main & pads.split & (1u << i)) != 0)
            pads.on[i] = static_cast<engine::StemMask>(pads.on[i] & ~bit);
    return pads;
}
} // namespace app
