// The curves behind the effects: a ducker's dip, a drive's bend, an EQ band, where a sweep stands. The effects
// (engine/Effects.cpp) play them and the FX page draws them (app/FxPictures.cpp), so a picture shows what is heard.
// Plain functions of the knobs, as shares (0 to 1) or in the knob's own unit. Fit for the audio thread.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <numbers>

namespace engine::shape
{
inline float dbGain(float db) noexcept
{
    return std::pow(10.0f, db / 20.0f);
}
// A sweep's height, -1 to 1, at its place, 0 to 1
inline float wave(float phase) noexcept
{
    return std::sin(2.0f * std::numbers::pi_v<float> * phase);
}

// An echo's and a reverb's amount: half way, both what came in and the effect are whole. Below it the effect goes,
// above it what came in.
inline float sendDry(float amount) noexcept
{
    return std::min(1.0f, 2.0f - 2.0f * amount);
}
inline float sendWet(float amount) noexcept
{
    return std::min(1.0f, 2.0f * amount);
}
// A wash by its amount: where the lows leave from and how much that place stands out, how long its hall rings, and how
// much of what is heard is the hall. Its knobs say where the first three end up.
inline float washCutHz(float amount, float full) noexcept
{
    return 10.0f * std::pow(full / 10.0f, amount);
}
inline float washPeak(float amount, float resonance) noexcept
{
    return 1.0f + 2.0f * resonance * amount;
}
inline float washSeconds(float amount, float full) noexcept
{
    return 0.2f * std::pow(full / 0.2f, amount);
}
inline float washWet(float amount) noexcept
{
    return 0.5f * amount;
}
// What goes into the hall for the seconds it rings: a little less for a long tail, which piles up
inline float washIn(float seconds) noexcept
{
    return std::pow(1.0f - std::pow(10.0f, -0.56f / seconds), 0.125f);
}
// What stays of an echo in the next one
inline float echoBack(float feedback) noexcept
{
    return 0.98f * feedback;
}
// The seconds a reverb takes to fall 60 dB
inline float reverbSeconds(float decay) noexcept
{
    return 0.3f * std::pow(40.0f, decay);
}
// What goes into it for those seconds, so a long tail is about as loud as a short one, and the lows it leaves out
inline float reverbIn(float seconds) noexcept
{
    return 0.5f * std::pow(seconds, -0.4f);
}
inline constexpr float kReverbLowHz = 150;

// How far down a ducker pushes, 0 to 1, at `part` (0 to 1) of a cycle `length` long. The attack ends with the cycle, so
// the sound is out of the way before the beat's hit. `attack` is in the unit of `length` and `release` a share of it.
// The curve is -50 to 50.
inline float duck(float part, float length, float attack, float release, float curve) noexcept
{
    const float at = part * length;
    attack = std::min(attack, 0.5f * length);
    release = std::min(release * length, length - attack);
    if (at < release)
        return std::pow(1.0f - at / release, std::exp2(curve / 25.0f));
    return std::max(0.0f, 1.0f - (length - at) / attack);
}

inline float chorusHz(float speed) noexcept
{
    return 0.05f * std::pow(100.0f, speed);
}
// A chorus's and a flanger's delay, and a phaser's middle, at a sweep's height
inline float chorusMs(float depth, float height) noexcept
{
    return 12.0f + 7.0f * depth * height;
}
inline float flangerMs(float delay, float depth, float height) noexcept
{
    return 0.3f + 8.0f * delay * delay + 2.5f * depth * (1.0f + height);
}
inline float phaserHz(float center, float depth, float height) noexcept
{
    return 200.0f * std::pow(20.0f, center) * std::exp2(2.0f * depth * height);
}

// Straight when quiet, never past 1
inline float soft(float x) noexcept
{
    x = std::clamp(x, -3.0f, 3.0f);
    const float s = x * x;
    return x * (27.0f + s) / (27.0f + 9.0f * s);
}
// The steps from 0 to full scale of so many bits, and a sample on the nearest one
inline float bitSteps(int bits) noexcept
{
    return static_cast<float>(1 << (bits - 1));
}
inline float coarse(float x, float steps) noexcept
{
    return static_cast<float>(static_cast<int>(std::clamp(x, -4.0f, 4.0f) * steps + (x < 0 ? -0.5f : 0.5f))) / steps;
}

// A compressor's gain in dB for a level in dB. Half of what it takes at full scale is made up for.
inline float compressorDb(float level, float threshold, float ratio) noexcept
{
    const float slope = 1.0f - 1.0f / ratio;
    return -slope * std::max(level - threshold, 0.0f) - 0.5f * slope * threshold;
}

// A second-order filter, its a0 divided out
struct Biquad
{
    float b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0;
};
inline constexpr float kEqLowHz = 220, kEqHighHz = 3500;
// The usual second-order shelves and bell (R. Bristow-Johnson's audio EQ cookbook). kind -1 low shelf, 0 peak, 1 high
// shelf.
inline Biquad eqBand(int kind, float hz, float db, float rate) noexcept
{
    const float a = std::pow(10.0f, db / 40.0f), w = 2.0f * std::numbers::pi_v<float> * hz / rate;
    const float c = std::cos(w), alpha = std::sin(w) / (2.0f * 0.7071f);
    float b0, b1, b2, a0, a1, a2;
    if (kind == 0)
    {
        b0 = 1 + alpha * a;
        b1 = a1 = -2 * c;
        b2 = 1 - alpha * a;
        a0 = 1 + alpha / a;
        a2 = 1 - alpha / a;
    }
    else
    {
        const auto s = static_cast<float>(kind);
        const float k = 2.0f * std::sqrt(a) * alpha;
        b0 = a * ((a + 1) + s * (a - 1) * c + k);
        b1 = -s * 2 * a * ((a - 1) + s * (a + 1) * c);
        b2 = a * ((a + 1) + s * (a - 1) * c - k);
        a0 = (a + 1) - s * (a - 1) * c + k;
        a1 = s * 2 * ((a - 1) - s * (a + 1) * c);
        a2 = (a + 1) - s * (a - 1) * c - k;
    }
    return {b0 / a0, b1 / a0, b2 / a0, a1 / a0, a2 / a0};
}
} // namespace engine::shape
