// How long MAIN has heard each take the same way, so a loop that stays too long shows, and which take gives way when
// every pad is full. Plain code, tested on the host (tests/wear_test.cpp).
#pragma once

#include "app/PadPage.h"
#include "engine/Takes.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <span>
#include <tuple>

namespace app
{
inline constexpr float kStaleBeats = 128; // 32 bars

class Wear
{
public:
    // Another take, groove or choice of stems is something new to hear
    struct Heard
    {
        std::uint32_t id = 0; // 0: no take
        engine::Groove groove{};
        engine::StemMask stems = engine::kAllStems;
        bool operator==(const Heard&) const = default;
    };
    // `beats` went by since the last call, and the master is `inBar` beats into its bar. A count goes up on the bar
    // lines, so every pad's does at once: one that starts within a bar starts at the nearest line.
    void update(int slot, const Heard& heard, bool onMain, float beats, float inBar) noexcept
    {
        auto& s = slots_[static_cast<std::size_t>(slot)];
        if (s.heard != heard)
            s = {heard, 0};
        if (onMain && heard.id != 0)
        {
            const float now = s.beats + std::max(beats, 0.0f);
            s.beats = std::max(s.beats, now + std::remainder(inBar - now, 4.0f)); // never back
        }
    }
    float beats(int slot) const noexcept { return slots_[static_cast<std::size_t>(slot)].beats; }
    bool stale(int slot) const noexcept { return beats(slot) >= kStaleBeats; }

    // The take heard longest among `among`, one bit each. -1 for none
    int most(std::uint32_t among) const noexcept
    {
        int best = -1;
        for (int i = 0; i < engine::kTakes; ++i)
            if ((among & (1u << i)) != 0 && (best < 0 || beats(i) > beats(best)))
                best = i;
        return best;
    }

private:
    struct Slot
    {
        Heard heard;
        float beats = 0;
    };
    std::array<Slot, engine::kTakes> slots_{};
};

// The pad a new take goes to when none is empty: never one that MAIN plays or is about to, or one of `kept`. A take no
// snapshot has (`stored`, one bit each) goes first, then one out of the headphones, where new takes start, then the one
// MAIN heard longest, then the oldest. -1: none can go.
inline int padToReuse(std::span<const engine::TakeInfo> takes, const PadPage& page, const Wear& wear,
                      std::uint32_t stored, std::uint32_t kept) noexcept
{
    int best = -1;
    const auto rank = [&](int slot)
    {
        const auto& t = takes[static_cast<std::size_t>(slot)];
        return std::tuple((stored & (1u << slot)) != 0, t.inPhones || t.cueWait, -wear.beats(slot), t.id);
    };
    for (int pad = 0; pad < kPadsPerPage; ++pad)
    {
        const int slot = page.slotOf(pad);
        if (slot < 0 || slot >= static_cast<int>(takes.size()) || (kept & (1u << slot)) != 0)
            continue;
        const auto& t = takes[static_cast<std::size_t>(slot)];
        if (t.state != engine::TakeState::Playing || t.next != engine::TakeState::Empty || t.clearing || t.switching ||
            t.onMain || t.startWait || t.stopWait)
            continue;
        if (best < 0 || rank(slot) < rank(best))
            best = slot;
    }
    return best;
}
} // namespace app
