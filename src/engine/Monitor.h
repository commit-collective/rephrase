// The input monitor: LINE IN mixed into the headphones, with the cued takes, so the DJ hears what comes in. It goes
// to PHONES only, never to MAIN: the function is given no MAIN to write to. It fades in and out over kRampFrames, and
// the unit's PHONES level scales it with the rest of PHONES. Plain code, tested on the host (tests/monitor_test.cpp).
#pragma once

#include "engine/Takes.h"

#include <algorithm>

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
} // namespace engine
