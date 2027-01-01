// Makes the columns of a waveform from audio, with its low, middle and high parts apart. A few additions and products
// a sample, no memory: fit for the audio thread, and used on the screen's thread for the takes.
#pragma once

#include "base/WaveColumn.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>

namespace engine
{
inline constexpr int kWaveColumnsPerSecond = 150; // as many as rekordbox's detailed waveform

class WaveSplitter
{
public:
    WaveSplitter() noexcept : WaveSplitter(44100) {}
    explicit WaveSplitter(double rate) noexcept : low_(share(kLowHz, rate)), high_(share(kHighHz, rate)) {}

    void add(float left, float right) noexcept
    {
        peak_ = std::max({peak_, std::fabs(left), std::fabs(right)});
        const float x = (left + right) * 0.5f;
        // Two gentle filters in a row on each side of a band
        raise(0, under(0, low_, under(1, low_, x)));
        const float overLow = over(2, low_, over(3, low_, x));
        raise(1, under(4, high_, under(5, high_, overLow)));
        raise(2, over(6, high_, over(7, high_, x)));
    }
    float peak() const noexcept { return peak_; }
    // The column of what was added since the last one. Its parts are as strong as rekordbox makes them in its coloured
    // waveforms: measured on tracks it analysed.
    base::WaveColumn take() noexcept
    {
        using C = base::WaveColumn;
        float low = bands_[0], mid = bands_[1] * kMidLift, high = bands_[2] * kHighLift;
        const float most = std::max({low, mid, high}), share = most > 0 ? 1 / most : 0;
        low *= share, mid *= share, high *= share;
        const C c{C::scaled(peak_), C::scaled(peak_ * low), C::scaled(peak_ * (0.7f * mid + 0.1f * (high - low))),
                  C::scaled(peak_ * std::min(high + 0.3f * mid - 0.1f * low, 1.0f))};
        peak_ = 0;
        bands_ = {};
        return c;
    }

private:
    static constexpr double kLowHz = 200, kHighHz = 2500;
    // Music is quieter the higher it goes: lifted, a hat counts as much as a kick
    static constexpr float kMidLift = 1.2f, kHighLift = 2.0f;

    static float share(double hz, double rate) noexcept
    {
        return static_cast<float>(1 - std::exp(-2 * std::numbers::pi * hz / rate));
    }
    float under(std::size_t k, float share, float x) noexcept { return held_[k] += share * (x - held_[k]); }
    float over(std::size_t k, float share, float x) noexcept { return x - under(k, share, x); }
    void raise(std::size_t band, float x) noexcept { bands_[band] = std::max(bands_[band], std::fabs(x)); }

    float low_, high_;
    float peak_ = 0;
    std::array<float, 8> held_{};
    std::array<float, 3> bands_{};
};
} // namespace engine
