// The build before a drop, on the touch strip: the finger's height is how far it goes, and what is pressed meanwhile
// is stacked for the drop, which comes once the finger lifts. STRIP HOLD keeps it going with no finger on it.
// The sound is engine/Tension.h. Plain code, tested on the host (tests/build_strip_test.cpp).
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace app
{
// What goes with a drop: pads on or off MAIN, or a snapshot. The last kind pressed is the one that stays.
struct DropStack
{
    std::uint32_t pads = 0; // one bit each
    std::uint32_t main = 0; // of those, the ones that come in. The others leave
    int snapshot = -1;      // 0 to 15, -1 for none
    bool operator==(const DropStack&) const = default;
};

class BuildStrip
{
public:
    static constexpr int kTop = 127; // the strip's top

    bool active() const noexcept { return held_ || latched_; }
    bool latched() const noexcept { return latched_; }
    float amount() const noexcept { return static_cast<float>(value_) / kTop; }
    const DropStack& stack() const noexcept { return stack_; }

    // The finger on the strip, at `value` from its bottom
    void touch(int value) noexcept
    {
        if (spent_)
            return;
        held_ = true;
        value_ = std::clamp(value, 0, kTop);
    }
    // The finger lifts. True when that is the drop: take the stack with end()
    bool lift() noexcept
    {
        const bool drops = held_ && ! latched_;
        held_ = spent_ = false;
        return drops;
    }
    // STRIP HOLD. True when it is the drop
    bool hold() noexcept
    {
        if (latched_)
            return true;
        latched_ = true; // with no build yet it only stacks
        return false;
    }
    // Pressed again, a pad is out of the stack
    void stackPad(int slot, bool onMain) noexcept
    {
        const std::uint32_t bit = 1u << slot;
        stack_.snapshot = -1;
        stack_.pads ^= bit;
        stack_.main &= ~bit;
        if ((stack_.pads & bit) != 0 && ! onMain)
            stack_.main |= bit;
    }
    void stackSnapshot(int index) noexcept
    {
        const int to = stack_.snapshot == index ? -1 : index;
        stack_ = {};
        stack_.snapshot = to;
    }
    // Over: gives what was stacked. A finger still on the strip does nothing until it lifts
    DropStack end() noexcept
    {
        const DropStack was = stack_;
        stack_ = {};
        spent_ = spent_ || held_;
        held_ = latched_ = false;
        value_ = 0;
        return was;
    }
    // The finger's lift was missed: only a build STRIP HOLD keeps goes on. True when one ended
    bool lost() noexcept
    {
        spent_ = false;
        const bool ends = held_ && ! latched_;
        held_ = false;
        if (ends)
            end();
        return ends;
    }

private:
    bool held_ = false, latched_ = false;
    bool spent_ = false; // the build ended under the finger
    int value_ = 0;
    DropStack stack_;
};

// The strip's lamps, from the bottom: how far the build goes, one as soon as there is one
inline std::array<bool, 8> buildStripLamps(float amount) noexcept
{
    std::array<bool, 8> lit{};
    const int count = std::clamp(static_cast<int>(std::lround(amount * 8)), 1, 8);
    std::fill_n(lit.begin(), count, true);
    return lit;
}
} // namespace app
