// STRIP HOLD, the gate before a drop: what is pressed while it is on waits, and all of it lands together on the launch
// quantize once it is off. Plain code, tested on the host (tests/drop_gate_test.cpp).
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <utility>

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
    static constexpr std::size_t kPads = 16;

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
    // Pressed again, each is out of the stack. `take` is the id of the pad's take
    void stackPad(int slot, bool onMain, std::uint32_t take) noexcept
    {
        const std::uint32_t bit = 1u << slot;
        stack_.snapshot = -1;
        stack_.pads ^= bit;
        stack_.main &= ~bit;
        if ((stack_.pads & bit) != 0 && ! onMain)
            stack_.main |= bit;
        takes_[static_cast<std::size_t>(slot)] = take;
    }
    void stackSnapshot(int index, const std::shared_ptr<const void>& what) noexcept
    {
        stack_.snapshot = stack_.snapshot == index ? -1 : index;
        stack_.pads = stack_.main = 0;
        snapshot_ = what;
    }
    void stackFxOff() noexcept { stack_.fxOff = ! stack_.fxOff; }
    // A pad whose take is another one now, or a snapshot stored over or deleted, is not what was pressed: out of the
    // stack, and given
    DropStack leaveChanged(std::span<const std::uint32_t, kPads> takes, const std::shared_ptr<const void>& snapshot)
    {
        DropStack left;
        for (std::size_t i = 0; i < takes.size(); ++i)
            if (const std::uint32_t bit = 1u << i; (stack_.pads & bit) != 0 && takes[i] != takes_[i])
                left.pads |= bit;
        stack_.pads &= ~left.pads;
        stack_.main &= ~left.pads;
        if (stack_.snapshot >= 0 && (snapshot == nullptr || snapshot != snapshot_.lock()))
            left.snapshot = std::exchange(stack_.snapshot, -1);
        return left;
    }
    // Another session: nothing of what was pressed is there
    void leaveTakes() noexcept
    {
        stack_.pads = stack_.main = 0;
        stack_.snapshot = -1;
    }

private:
    bool on_ = false;
    DropStack stack_;
    std::array<std::uint32_t, kPads> takes_{}; // the takes the pads had when pressed
    std::weak_ptr<const void> snapshot_;       // what the step held. The history counts its owners, never one here
};
} // namespace app
