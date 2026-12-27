// The touch strip plays MAIN's effect: a touch turns it on, the finger's height is its amount, and it is as FX ON and
// FX LEVEL have it once the finger lifts. Plain code, tested on the host (tests/drop_gate_test.cpp).
#pragma once

#include <algorithm>
#include <array>
#include <cmath>

namespace app
{
class StripFx
{
public:
    static constexpr int kTop = 127; // the strip's top

    bool playing() const noexcept { return playing_; }
    int percent() const noexcept { return percent_; }

    // The finger on the strip, at `value` from its bottom. True when that plays
    bool touch(int value) noexcept
    {
        if (spent_)
            return false;
        held_ = playing_ = true;
        percent_ = (std::clamp(value, 0, kTop) * 100 + kTop / 2) / kTop;
        return true;
    }
    // The finger lifts. `stays`: the effect plays on at its height. True when it ends
    bool lift(bool stays) noexcept
    {
        held_ = spent_ = false;
        const bool ends = playing_ && ! stays;
        playing_ = playing_ && stays;
        return ends;
    }
    // FX LEVEL moves: it takes over from a finger that is gone
    void level(int percent) noexcept
    {
        if (playing_ && ! held_)
            percent_ = percent;
    }
    // Over. A finger still on the strip does nothing until it lifts
    void end() noexcept
    {
        spent_ = spent_ || held_;
        held_ = playing_ = false;
    }

private:
    bool held_ = false, playing_ = false;
    bool spent_ = false; // it ended under the finger
    int percent_ = 0;
};

// The strip's lamps, from the bottom: the amount, one as soon as it plays
inline std::array<bool, 8> stripFxLamps(int percent) noexcept
{
    std::array<bool, 8> lit{};
    std::fill_n(lit.begin(), std::clamp(static_cast<int>(std::lround(percent * 0.08)), 1, 8), true);
    return lit;
}
// FX LEVEL's, while the strip plays nothing: none at 0
inline std::array<bool, 8> fxLevelLamps(int percent) noexcept
{
    return percent > 0 ? stripFxLamps(percent) : std::array<bool, 8>{};
}
} // namespace app
