// The input monitor: LINE IN, or the take that is the input, mixed into the headphones so the DJ hears it. It goes
// to PHONES only, never to MAIN: the function is given no MAIN to write to. It fades in and out over kRampFrames, and
// the unit's PHONES level scales it with the rest of PHONES. Plain code, tested on the host (tests/monitor_test.cpp).
#pragma once

#include "engine/Takes.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace engine
{
// Adds the input (right from left when there is no right) to PHONES over `frames`. `gain` is the monitor's level now,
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
// The input monitor from period to period. When its source changes, what it last played fades out while the new source
// fades in, without a step.
class InputMonitor
{
public:
    void process(const float* inL, const float* inR, float* phonesL, float* phonesR, int frames, bool on) noexcept
    {
        monitorInto(inL, inR, phonesL, phonesR, frames, on, gain_);
        const auto last = [&](const float* x, const float* other)
        {
            const float* from = x != nullptr ? x : other;
            return from != nullptr && frames > 0 ? from[frames - 1] * gain_ : 0.0f;
        };
        last_ = {last(inL, inR), last(inR, inL)};
        constexpr float kStep = 1.0f / kRampFrames;
        for (int i = 0; i < frames && tailGain_ > 0; ++i)
        {
            tailGain_ = std::max(0.0f, tailGain_ - kStep);
            if (phonesL != nullptr)
                phonesL[i] += tail_[0] * tailGain_;
            if (phonesR != nullptr)
                phonesR[i] += tail_[1] * tailGain_;
        }
    }
    void cut() noexcept
    {
        for (std::size_t c = 0; c < tail_.size(); ++c)
            tail_[c] = tail_[c] * tailGain_ + last_[c];
        last_ = {};
        tailGain_ = 1;
        gain_ = 0;
    }

private:
    float gain_ = 0, tailGain_ = 0;
    std::array<float, 2> last_{}, tail_{};
};
// The takes' PHONES, faded out over kRampFrames while `on` is false and back in when it is true again. `gain` is the
// caller's, from call to call.
inline void fadeTakes(float* left, float* right, int frames, bool on, float& gain) noexcept
{
    constexpr float kStep = 1.0f / kRampFrames;
    const float target = on ? 1.0f : 0.0f;
    if (gain == 1.0f && on)
        return;
    for (int i = 0; i < frames; ++i)
    {
        gain = gain < target ? std::min(target, gain + kStep) : std::max(target, gain - kStep);
        left[i] *= gain;
        right[i] *= gain;
    }
}
// The takes play ahead by the round trip, the frames from the input to the output, so they land on the deck's beat
// where it is heard. The monitored input cannot be ahead: it comes out that much after a take of the same input. While
// the monitor is on, the takes in PHONES are held back by the round trip, so the two line up. MAIN keeps the advance.
// The change fades the takes out over kRampFrames, switches and fades them back in. Held back, they stay silent while
// the delay replays what was already heard, so no hit comes twice. Back to as they are, what was held is let go.
class PhonesAlign
{
public:
    static constexpr int kMaxDelay = 8192; // frames: 186 ms at 44.1 kHz, well over any round trip

    // Adds the takes' PHONES `l` and `r` to `outL` and `outR`, held back by `delay` frames as far as `on` says.
    void process(const float* l, const float* r, float* outL, float* outR, int frames, bool on, int delay) noexcept
    {
        delay = std::clamp(delay, 0, kMaxDelay - 1);
        constexpr float kStep = 1.0f / kRampFrames;
        for (int i = 0; i < frames; ++i)
        {
            const float nowL = l[i], nowR = r[i];
            buffer_[write_] = {nowL, nowR};
            const auto& back = buffer_[(write_ - static_cast<std::size_t>(delay)) & kMask];
            write_ = (write_ + 1) & kMask;
            if (on != held_) // out first, then the other way
            {
                gain_ = std::max(0.0f, gain_ - kStep);
                if (gain_ == 0)
                {
                    held_ = on;
                    wait_ = on ? delay : 0;
                }
            }
            else if (wait_ > 0)
                --wait_;
            else
                gain_ = std::min(1.0f, gain_ + kStep);
            const float sl = held_ ? back[0] : nowL, sr = held_ ? back[1] : nowR;
            if (outL != nullptr)
                outL[i] += sl * gain_;
            if (outR != nullptr)
                outR[i] += sr * gain_;
        }
    }

private:
    static constexpr std::size_t kMask = kMaxDelay - 1;
    std::array<std::array<float, 2>, kMaxDelay> buffer_{};
    std::size_t write_ = 0;
    bool held_ = false; // held back by the delay
    float gain_ = 1;
    int wait_ = 0; // frames still silent after the switch to held back
};
} // namespace engine
