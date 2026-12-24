// The build before a drop, on everything Rephrase plays on MAIN: the lows leave and an echo of half a beat fills in as
// it goes up. It ends at once, on the frame of the drop, so the first hit after it is heard whole.
// Plain code, tested on the host (tests/tension_test.cpp).
#pragma once

#include "engine/Effects.h"
#include "engine/TakeVoice.h"

#include <algorithm>
#include <cmath>

namespace engine
{
class Tension
{
public:
    void attach(float* lineFloats) noexcept { line_.attach(lineFloats); } // kFxLineFloats of them
    // 0 to 1. At 0 it is still held, and leaves the sound as it is
    void set(float amount) noexcept
    {
        wanted_ = std::clamp(amount, 0.0f, 1.0f);
        on_ = on_ || wanted_ > 0;
    }
    void end() noexcept
    {
        on_ = false;
        wanted_ = 0;
    }
    bool idle() const noexcept { return ! on_ && mix_ == 0; }

    void process(float* l, float* r, int frames, const FxClock& clock, double rate) noexcept
    {
        if (idle() || ! line_.attached())
            return;
        const double half = clock.perFrame > 0 ? 0.5 / clock.perFrame : rate / 4;
        const auto delay = static_cast<float>(std::clamp(half, 1.0, static_cast<double>(kFxLineFrames - 2)));
        if (delay_ == 0)
            delay_ = delay;
        for (int i = 0; i < frames; ++i)
        {
            mix_ = std::clamp(mix_ + (on_ ? kFade : -kFade), 0.0f, 1.0f);
            if (mix_ == 0) // over: the next one starts afresh
            {
                filter_.reset();
                line_.forget();
                amount_ = delay_ = 0;
                return;
            }
            if (on_)
                amount_ += kGlide * (wanted_ - amount_);
            delay_ += kGlide * (delay - delay_);
            float x = l[i], y = r[i], backL = 0, backR = 0;
            filter_.next(static_cast<int>(std::lround(amount_ * kTopStep)), static_cast<float>(rate), x, y);
            line_.between(delay_, backL, backR);
            const float again = kAgain * amount_;
            line_.push(kInto * amount_ * x + again * backL, kInto * amount_ * y + again * backR);
            l[i] += mix_ * (x + backL - l[i]);
            r[i] += mix_ * (y + backR - r[i]);
        }
    }

private:
    static constexpr float kFade = 1.0f / 128; // a frame: about 3 ms from one to the other
    static constexpr float kGlide = 0.002f;
    static constexpr float kTopStep = 15; // the filter's, of kFilterSteps: about 2 kHz
    static constexpr float kInto = 0.4f;  // what goes into the echo at the top
    static constexpr float kAgain = 0.5f; // what comes back into it at the top

    DjFilter filter_;
    FxLine line_;
    bool on_ = false;
    float wanted_ = 0, amount_ = 0, mix_ = 0, delay_ = 0;
};
} // namespace engine
