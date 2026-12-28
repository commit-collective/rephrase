// A tempo tapped on a key, with its beats: the first tap is beat 1 of a bar. Plain code with the time passed in,
// tested on the host (tests/own_clock_test.cpp).
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <optional>

namespace app
{
class TapTempo
{
public:
    static constexpr int kNeeded = 4; // taps before they count, a bar

    struct Beat
    {
        double bpm = 0;    // whole
        double beatMs = 0; // the last tap's beat, evened out over the taps
        int barBeat = 1;   // 1 to 4
    };

    // A tap at `nowMs`. The tempo and its beat once there are enough. A long wait, or a tap far off the ones before,
    // starts over with this one as beat 1.
    std::optional<Beat> tap(double nowMs) noexcept
    {
        if (count_ > 0)
        {
            const double gap = nowMs - last();
            const double want = count_ > 1 ? (last() - first()) / (kept() - 1) : gap;
            if (gap > kLongestMs || gap < kShortestMs || std::fabs(gap - want) > want * kOff)
                count_ = 0;
        }
        at_[static_cast<std::size_t>(count_) % at_.size()] = nowMs;
        ++count_;
        if (count_ < kNeeded)
            return std::nullopt;
        // The line through the taps: its slope is the beat, and its end the last one
        const int n = kept();
        double meanMs = 0;
        for (int i = 0; i < n; ++i)
            meanMs += (tapAt(i) - first()) / n;
        const double meanI = (n - 1) / 2.0;
        double up = 0, over = 0;
        for (int i = 0; i < n; ++i)
        {
            up += (i - meanI) * (tapAt(i) - first() - meanMs);
            over += (i - meanI) * (i - meanI);
        }
        const double beat = up / over;
        return Beat{std::round(60000.0 / beat), first() + meanMs + beat * (n - 1 - meanI), (count_ - 1) % 4 + 1};
    }
    int count() const noexcept { return count_; }
    // Whether the last tap is less than `ms` ago
    bool within(double ms, double nowMs) const noexcept { return count_ > 0 && nowMs - last() < ms; }

private:
    static constexpr double kShortestMs = 200, kLongestMs = 1500; // 300 and 40 BPM
    static constexpr double kOff = 0.3;                           // of a beat: another tempo, not an uneven hand

    int kept() const noexcept { return std::min(count_, static_cast<int>(at_.size())); }
    // The kept taps, the oldest first
    double tapAt(int i) const noexcept { return at_[static_cast<std::size_t>(count_ - kept() + i) % at_.size()]; }
    double first() const noexcept { return tapAt(0); }
    double last() const noexcept { return tapAt(kept() - 1); }

    std::array<double, 16> at_{};
    int count_ = 0;
};
} // namespace app
