// The pads on the LOOP page: the 16 beats MAIN goes round in, and its loop from one beat to another. With no loop, a
// press is its IN and the next one its OUT, both in it. With one on, a press moves the end that is nearest. The knobs
// set its length and move it. Plain code, tested on the host (tests/loop_pads_test.cpp).
#pragma once

#include "engine/Looper.h"

#include <algorithm>
#include <cmath>
#include <optional>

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

// By a beat a click, or its own length when that is shorter. `fine`: an eighth of a beat
inline engine::LoopSpec loopMoved(engine::LoopSpec s, int clicks, bool fine) noexcept
{
    const int step = fine ? 1 : std::min(s.length, engine::kLoopUnitsPerBeat);
    s.start = std::clamp(s.start + clicks * step, 0, engine::kLoopRoundUnits - s.length);
    return s;
}

class LoopPads
{
public:
    // The loop a press on a beat asks for, with `now` on MAIN. None for an IN, which waits for its OUT, and when
    // nothing changes
    std::optional<engine::LoopSpec> press(int pad, const engine::LoopSpec& now) noexcept
    {
        if (pad < 0 || pad >= engine::kLoopRoundBeats)
            return {};
        LoopEnds to{pad, pad};
        if (now.on())
        {
            in_ = -1;
            to = loopEnds(now);
            if (std::abs(pad - to.in) < std::abs(pad - to.out))
                to.in = pad;
            else
                to.out = pad;
        }
        else if (in_ < 0)
        {
            in_ = pad;
            return {};
        }
        else
        {
            to = {std::min(in_, pad), std::max(in_, pad)};
            in_ = -1;
        }
        constexpr int beat = engine::kLoopUnitsPerBeat;
        const engine::LoopSpec next{(to.out - to.in + 1) * beat, to.in * beat};
        return next == now ? std::nullopt : std::optional(next);
    }

    int in() const noexcept { return in_; } // the IN that waits for its OUT, -1 for none
    void cancel() noexcept { in_ = -1; }

private:
    int in_ = -1;
};
} // namespace app
