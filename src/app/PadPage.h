// The pads' page: which take slot each of the 16 pads plays, and so which recorded take (its id). Everything that goes
// from a pad to a take, or back, goes through it: the panel's pads, the screen's, their lamps and the timeline's rows.
// One page of 16 for now, pad n on slot n. Plain code, tested on the host (tests/home_commands_test.cpp).
#pragma once

#include "engine/TakesSnapshot.h"

#include <cstdint>

namespace app
{
inline constexpr int kPadsPerPage = 16;

class PadPage
{
public:
    // The slot a pad plays, 0 to 15, or -1 for none
    int slotOf(int pad) const noexcept
    {
        const int slot = page_ * kPadsPerPage + pad;
        return pad >= 0 && pad < kPadsPerPage && slot < engine::kTakes ? slot : -1;
    }
    // The pad a slot shows on, 0 to 15, or -1 when it is on another page
    int padOf(int slot) const noexcept
    {
        const int pad = slot - page_ * kPadsPerPage;
        return pad >= 0 && pad < kPadsPerPage ? pad : -1;
    }
    // The recorded take on a pad, 0 for none
    std::uint32_t takeOf(int pad, const engine::TakesSnapshot& s) const noexcept
    {
        const int slot = slotOf(pad);
        return slot < 0 ? 0 : s.takes[static_cast<std::size_t>(slot)].id;
    }

private:
    int page_ = 0;
};
} // namespace app
