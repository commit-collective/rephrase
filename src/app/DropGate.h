// STRIP HOLD, the gate before a drop: what is pressed while it is on waits, and all of it lands together on the launch
// quantize once it is off. Plain code, tested on the host (tests/drop_gate_test.cpp).
#pragma once

#include <cstdint>

namespace app
{
// What waits: pads on or off MAIN, or a snapshot, and MAIN's effect. Of pads and snapshots, the last kind pressed is
// the one that stays.
struct DropStack
{
    std::uint32_t pads = 0; // one bit each
    std::uint32_t main = 0; // of those, the ones that come in. The others leave
    int snapshot = -1;      // 0 to 15, -1 for none
    bool fxOff = false;     // MAIN's effect goes off
    bool operator==(const DropStack&) const = default;
};

class DropGate
{
public:
    bool on() const noexcept { return on_; }
    const DropStack& stack() const noexcept { return stack_; }

    void open() noexcept { on_ = true; }
    // Off: gives what waited
    DropStack close() noexcept
    {
        const DropStack was = stack_;
        stack_ = {};
        on_ = false;
        return was;
    }
    // Pressed again, each is out of the stack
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
        stack_.snapshot = stack_.snapshot == index ? -1 : index;
        stack_.pads = stack_.main = 0;
    }
    void stackFxOff() noexcept { stack_.fxOff = ! stack_.fxOff; }

private:
    bool on_ = false;
    DropStack stack_;
};
} // namespace app
