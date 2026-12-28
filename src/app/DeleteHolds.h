// SHIFT and a step key with a snapshot, held for a second, delete the snapshot (due). SHIFT and an occupied pad, held
// as long, delete its take once let go (letGo), since a pad still held may be copied (docs/manual.md). A hold ends when
// the pad or SHIFT is released, and on anything that could hide a release: the settings page taking the panel, or panel
// events lost. A take is never deleted on a release the app did not see. Tested in tests/delete_holds_test.cpp.
#pragma once

#include "engine/Scheduler.h"

#include <algorithm>
#include <array>
#include <cstddef>

namespace app
{
template <int N = engine::kTakes> class DeleteHolds
{
public:
    static constexpr double kHoldMs = 1000;

    DeleteHolds() { cancel(); }
    void press(int slot, double nowMs) noexcept
    {
        if (! valid(slot))
            return;
        since_[static_cast<std::size_t>(slot)] = nowMs;
        down_ = slot;
    }
    // True when the slot was held for less than kHoldMs: a tap. A longer hold is left for due(), even when its release
    // comes before the frame that would have seen it.
    bool release(int slot, double nowMs) noexcept
    {
        if (slot == down_)
            down_ = -1;
        if (! valid(slot) || since_[static_cast<std::size_t>(slot)] < 0)
            return false;
        if (nowMs - since_[static_cast<std::size_t>(slot)] >= kHoldMs)
            return false;
        since_[static_cast<std::size_t>(slot)] = -1;
        return true;
    }
    // Ends the slot's hold. True when it lasted kHoldMs: what is deleted on the release, not by due(), goes now.
    bool letGo(int slot, double nowMs) noexcept
    {
        const bool whole = over(slot, nowMs);
        release(slot, nowMs);
        spend(slot);
        return whole;
    }
    // The slot is still held and has been for kHoldMs
    bool over(int slot, double nowMs) const noexcept
    {
        return held(slot) && nowMs - since_[static_cast<std::size_t>(slot)] >= kHoldMs;
    }
    // How much of kHoldMs a slot has been held for, 0 to 1
    double share(int slot, double nowMs) const noexcept
    {
        return held(slot) ? std::clamp((nowMs - since_[static_cast<std::size_t>(slot)]) / kHoldMs, 0.0, 1.0) : 0;
    }
    void cancel() noexcept
    {
        since_.fill(-1);
        down_ = -1;
    }
    // The slot pressed last while it is still down, its hold ended or not, or -1. What a copy is made from.
    int down() const noexcept { return down_; }
    // The slot's hold is for something else: its release is no tap, and it is never due
    void spend(int slot) noexcept
    {
        if (valid(slot))
            since_[static_cast<std::size_t>(slot)] = -1;
    }
    bool held(int slot) const noexcept { return valid(slot) && since_[static_cast<std::size_t>(slot)] >= 0; }
    // A slot held for kHoldMs, its hold then ended, or -1 when none is
    int due(double nowMs) noexcept
    {
        for (std::size_t i = 0; i < since_.size(); ++i)
            if (since_[i] >= 0 && nowMs - since_[i] >= kHoldMs)
            {
                since_[i] = -1;
                return static_cast<int>(i);
            }
        return -1;
    }

private:
    static bool valid(int slot) noexcept { return slot >= 0 && slot < N; }
    std::array<double, N> since_{}; // when each hold began, -1 for none
    int down_ = -1;
};
} // namespace app
