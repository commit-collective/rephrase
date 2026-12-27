// What a pad of the stem page does to the takes: one stem of each type plays on MAIN at a time. A stem turned on comes
// out of the other takes on MAIN unless it is added to them, and a take that is not there comes in with that stem
// alone. Plain code, tested on the host (tests/stem_swap_test.cpp).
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

enum class StemPress
{
    Swap,  // the other takes on MAIN drop the stem
    Add,   // they keep theirs
    Quiet, // Add, and a take that is not on MAIN changes without coming in
};

// The pads once `stem` of the split take `slot` is pressed
inline StemPads pressStem(StemPads pads, int slot, engine::Stem stem, StemPress how) noexcept
{
    const std::uint32_t take = 1u << slot;
    const engine::StemMask bit = engine::stemBit(stem);
    auto& mine = pads.on[static_cast<std::size_t>(slot)];
    const bool joins = how != StemPress::Quiet && (pads.main & take) == 0;
    mine = joins ? bit : static_cast<engine::StemMask>(mine ^ bit);
    if (how == StemPress::Quiet)
        return pads;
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
} // namespace app
