// The input monitor: LINE IN mixed into the headphones, with the cued takes, so the DJ hears what comes in. It goes
// to PHONES only, never to MAIN: the function is given no MAIN to write to. It fades in and out over kRampFrames, and
// the unit's PHONES level scales it with the rest of PHONES. Plain code, tested on the host (tests/monitor_test.cpp).
#pragma once

#include "engine/Takes.h"

#include <algorithm>
#include <array>

namespace engine
{
// Adds LINE IN (right from left when there is no right) to PHONES over `frames`. `gain` is the monitor's level now,
// carried from one period to the next, moving toward 1 when `on`, else 0.
inline void monitorInto(const float* inL, const float* inR, float* phonesL, float* phonesR, int frames, bool on,
                        float& gain) noexcept
{
    if (inL == nullptr && inR == nullptr)
        return;
    if (inR == nullptr)
        inR = inL;
    if (inL == nullptr)
        inL = inR;
    constexpr float kStep = 1.0f / kRampFrames;
    const float target = on ? 1.0f : 0.0f;
    for (int i = 0; i < frames; ++i)
    {
        gain = gain < target ? std::min(target, gain + kStep) : std::max(target, gain - kStep);
        if (gain <= 0)
            continue;
        if (phonesL != nullptr)
            phonesL[i] += inL[i] * gain;
        if (phonesR != nullptr)
            phonesR[i] += inR[i] * gain;
    }
}
// The takes play ahead by the round trip, the frames from the input to the output, so they land on the deck's beat
// where it is heard. The monitored input cannot be ahead: it comes out that much after a take of the same input. While
// the monitor is on, the takes in PHONES are held back by the round trip, so the two line up. MAIN keeps the advance.
// The change crossfades over kRampFrames, between the takes as they are and held back, so it never clicks.
class PhonesAlign
{
public:
    static constexpr int kMaxDelay = 8192; // frames: 186 ms at 44.1 kHz, well over any round trip

    // Adds the takes' PHONES `l` and `r` to `outL` and `outR`, held back by `delay` frames as far as `on` says.
    void process(const float* l, const float* r, float* outL, float* outR, int frames, bool on, int delay) noexcept
    {
        delay = std::clamp(delay, 0, kMaxDelay - 1);
        constexpr float kStep = 1.0f / kRampFrames;
        const float target = on ? 1.0f : 0.0f;
        for (int i = 0; i < frames; ++i)
        {
            const float nowL = l[i], nowR = r[i];
            buffer_[write_] = {nowL, nowR};
            const auto& back = buffer_[(write_ - static_cast<std::size_t>(delay)) & kMask];
            write_ = (write_ + 1) & kMask;
            mix_ = mix_ < target ? std::min(target, mix_ + kStep) : std::max(target, mix_ - kStep);
            if (outL != nullptr)
                outL[i] += nowL + (back[0] - nowL) * mix_;
            if (outR != nullptr)
                outR[i] += nowR + (back[1] - nowR) * mix_;
        }
    }

private:
    static constexpr std::size_t kMask = kMaxDelay - 1;
    std::array<std::array<float, 2>, kMaxDelay> buffer_ {};
    std::size_t write_ = 0;
    float mix_ = 0; // 0 as they are, 1 held back
};
} // namespace engine
