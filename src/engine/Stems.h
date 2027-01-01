// A take split into its stems (drums, bass, vocals and other), and how much of each it plays. Plain code for the audio
// thread, no allocation, tested on the host (tests/take_voice_test.cpp).
//
// The stems of a take are one buffer of its length, their channels side by side in each frame, so one read fetches
// them all. With every stem on, the take plays its own audio, as before the split, and the stems cost nothing.
#pragma once

#include "base/simd/F32x4.h"
#include "engine/Level.h"

#include <algorithm>
#include <array>
#include <cstdint>

namespace engine
{
enum class Stem : std::uint8_t // in the order they lie in a frame
{
    Drums,
    Bass,
    Vocals,
    Other,
};
inline constexpr int kStems = 4;
inline constexpr int kStemChannels = 2 * kStems; // floats a frame: left and right of each stem

// Which stems a take plays, a bit each
using StemMask = std::uint8_t;
inline constexpr StemMask kAllStems = (1u << kStems) - 1;
inline constexpr StemMask stemBit(Stem s) noexcept
{
    return static_cast<StemMask>(1u << static_cast<unsigned>(s));
}

// The level each stem plays at while it is on, in tenths of a dB. 0 is as it was split, the most there is.
using StemLevels = std::array<std::int16_t, kStems>;
// What a take plays of stem `s`: 0 while it is off
inline float stemGain(StemMask on, const StemLevels& levels, int s) noexcept
{
    return (on >> s & 1) != 0 ? levelGain(levels[static_cast<std::size_t>(s)]) : 0.0f;
}

// The gains of a take's own audio and of its stems. They glide in a straight line over kGlideFrames, so a stem comes in
// and out without a click, and the change between the take's own audio and its stems is a crossfade.
class StemMix
{
public:
    static constexpr int kGlideFrames = 256;

    void aim(bool split, StemMask on, const StemLevels& levels = {}) noexcept
    {
        const bool whole = ! split || ((on & kAllStems) == kAllStems && levels == StemLevels{});
        if (whole == whole_ && (whole || (on == on_ && levels == levels_)))
            return;
        whole_ = whole;
        on_ = on;
        levels_ = levels;
        for (int s = 0; s < kStems; ++s)
            to_[s] = whole ? 0.0f : stemGain(on, levels, s);
        left_ = kGlideFrames;
        wholeStep_ = (wholeTo() - gain_) / kGlideFrames;
        for (int s = 0; s < kStems; ++s)
            step_[s] = (to_[s] - lanes_[2 * s]) / kGlideFrames;
    }
    void settle() noexcept
    {
        left_ = 0;
        gain_ = wholeTo();
        for (int s = 0; s < kStems; ++s)
            setGain(s, to_[s]);
    }
    void next() noexcept // one frame on
    {
        if (left_ == 0)
            return;
        if (--left_ == 0)
        {
            settle();
            return;
        }
        gain_ += wholeStep_;
        for (int s = 0; s < kStems; ++s)
            setGain(s, lanes_[2 * s] + step_[s]);
    }
    bool settled() const noexcept { return left_ == 0; }
    bool wholeOnly() const noexcept { return left_ == 0 && whole_; } // the stems are not read
    float whole() const noexcept { return gain_; }
    // How much of stem `s` is heard, or about to be once the glide ends. 1 for each while the take plays its own audio
    float heard(int s) const noexcept { return whole_ ? 1.0f : to_[s]; }

    // The stems of two frames next to each other, `frac` of the way from `a` to `b`, mixed
    void mix(const float* a, const float* b, float frac, float& l, float& r) const noexcept
    {
        using base::simd::F32x4;
        const auto part = [&](int at)
        {
            const F32x4 from = F32x4::load(a + at);
            return (from + (F32x4::load(b + at) - from) * F32x4::splat(frac)) * F32x4::load(lanes_ + at);
        };
        float sum[4];
        (part(0) + part(4)).store(sum);
        l = sum[0] + sum[2];
        r = sum[1] + sum[3];
    }

private:
    float wholeTo() const noexcept { return whole_ ? 1.0f : 0.0f; }
    void setGain(int s, float gain) noexcept { lanes_[2 * s] = lanes_[2 * s + 1] = gain; }

    bool whole_ = true;
    StemMask on_ = kAllStems;
    StemLevels levels_{};
    float to_[kStems]{}; // the gains it glides to
    int left_ = 0;       // frames of the glide left
    float gain_ = 1, wholeStep_ = 0;
    float lanes_[kStemChannels]{}; // each stem's gain, for its left and its right
    float step_[kStems]{};
};
} // namespace engine
