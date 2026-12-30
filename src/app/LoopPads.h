// The pads on view D: the 16 beats MAIN goes round in, and its loop from one beat to another. With no loop, a
// press is its IN and the next one its OUT, both in it. With one on, a pad moves the end that is nearest as it is let
// go, since a second pad pressed while it is held loops from one to the other instead. The knobs set its length and
// move it. Plain code, tested on the host (tests/loop_pads_test.cpp).
#pragma once

#include "engine/Looper.h"

#include <algorithm>
#include <cmath>
#include <optional>
#include <utility>

namespace app
{
inline constexpr int kLoopLengthKnob = 1, kLoopMoveKnob = 2;

// The beat of a pad, 0 to 15 from the bottom left, and the pad of a beat. Beats run from the top row down, a bar a row,
// like the steps on the panel.
inline constexpr int loopBeatOf(int pad) noexcept
{
    constexpr int kAcross = 4;
    return engine::kLoopRoundBeats - kAcross - pad / kAcross * kAcross + pad % kAcross;
}

// The first and the last beat a loop has a part of
struct LoopEnds
{
    int in = 0, out = 0;
};
inline constexpr LoopEnds loopEnds(const engine::LoopSpec& s) noexcept
{
    return {s.start / engine::kLoopUnitsPerBeat, (s.start + s.length - 1) / engine::kLoopUnitsPerBeat};
}

// Twice or half as long a click, to a power of two. It starts earlier when there is no room after it.
inline engine::LoopSpec loopLonger(engine::LoopSpec s, int clicks) noexcept
{
    for (; clicks > 0 && s.length < engine::kLoopRoundUnits; --clicks)
    {
        int to = 1;
        while (to <= s.length)
            to *= 2;
        s.length = to;
    }
    for (; clicks < 0 && s.length > 1; ++clicks)
    {
        int to = 1;
        while (to * 2 < s.length)
            to *= 2;
        s.length = to;
    }
    s.start = std::min(s.start, engine::kLoopRoundUnits - s.length);
    return s;
}

// By a beat a click, whole inside the round
inline engine::LoopSpec loopMoved(engine::LoopSpec s, int clicks) noexcept
{
    constexpr int beat = engine::kLoopUnitsPerBeat;
    const int last = (engine::kLoopRoundUnits - s.length) / beat;
    s.start = std::clamp(s.start / beat + clicks, 0, last) * beat;
    return s;
}

class LoopPads
{
public:
    // The loop a press on a beat asks for, with `now` on MAIN. None for an IN, which waits for its OUT, for a pad that
    // waits to be let go, and when nothing changes
    std::optional<engine::LoopSpec> press(int pad, const engine::LoopSpec& now) noexcept
    {
        if (pad < 0 || pad >= engine::kLoopRoundBeats)
            return {};
        if (held_ >= 0 && held_ != pad) // it stays the one end while it is held
        {
            moves_ = false;
            in_ = -1;
            return between(held_, pad, now);
        }
        held_ = pad;
        moves_ = now.on();
        const int in = std::exchange(in_, -1);
        if (moves_)
            return {};
        if (in >= 0)
            return between(in, pad, now);
        in_ = pad;
        return {};
    }

    // The loop a pad let go asks for: the end that is nearest moves to it, unless another pad was pressed meanwhile
    std::optional<engine::LoopSpec> release(int pad, const engine::LoopSpec& now) noexcept
    {
        if (pad != held_)
            return {};
        const bool moves = moves_;
        letGo();
        if (! moves || ! now.on())
            return {};
        const LoopEnds is = loopEnds(now);
        const bool in = pad < is.in || (pad < is.out && pad - is.in < is.out - pad);
        return in ? between(pad, is.out, now) : between(is.in, pad, now);
    }

    int in() const noexcept { return in_; }                   // the IN that waits for its OUT, -1 for none
    int held() const noexcept { return moves_ ? held_ : -1; } // the pad that moves an end once let go, -1 for none
    void letGo() noexcept                                     // its release will not come, or does nothing
    {
        held_ = -1;
        moves_ = false;
    }
    void cancel() noexcept
    {
        in_ = -1;
        letGo();
    }

private:
    static std::optional<engine::LoopSpec> between(int a, int b, const engine::LoopSpec& now) noexcept
    {
        constexpr int beat = engine::kLoopUnitsPerBeat;
        const engine::LoopSpec next{(std::abs(b - a) + 1) * beat, std::min(a, b) * beat};
        return next == now ? std::nullopt : std::optional(next);
    }

    int in_ = -1, held_ = -1;
    bool moves_ = false;
};
} // namespace app
