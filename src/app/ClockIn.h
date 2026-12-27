// The beats of a MIDI clock that comes in: 24 pulses a beat, and Start for beat 1. The pulses come a little early or
// late, so a beat lies on a line through the last ones. Plain code with the time passed in, tested on the host
// (tests/clock_in_test.cpp).
#pragma once

#include "app/OwnClock.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>

namespace app
{
class ClockIn
{
public:
    static constexpr int kPulses = 24;              // in a beat
    static constexpr double kLostMs = 500;          // without a pulse: the clock ended
    static constexpr int kNeeded = kPulses / 2 + 1; // pulses before a first tempo counts

    // A message of the input `port`, read at `ms`. The first port that sends a clock keeps it until its pulses end.
    void message(std::span<const std::uint8_t> bytes, int port, double ms) noexcept
    {
        if (bytes.empty() || ! uses(bytes))
            return;
        if (port != port_ && ms - lastMs_ < kLostMs)
            return;
        if (ms - lastMs_ >= kLostMs)
            forget();
        port_ = port;
        lastMs_ = ms;
        switch (bytes[0])
        {
        case kPulse:
            pulse(ms);
            break;
        case kStart:
            songAt_ = 0;
            begin();
            break;
        case kContinue:
            begin();
            break;
        case kStop:
            songAt_ = next_;
            break;
        default: // the song position, in sixteenths. Continue goes on from it
            songAt_ = static_cast<std::uint32_t>(bytes[1] | bytes[2] << 7) * (kPulses / 4);
            break;
        }
    }
    // Its last beat, none while no clock comes in
    std::optional<ClockBeat> beat(double nowMs) const noexcept
    {
        return nowMs - lastMs_ < kLostMs ? beat_ : std::nullopt;
    }

private:
    static constexpr std::uint8_t kSongPosition = 0xF2, kPulse = 0xF8, kStart = 0xFA, kContinue = 0xFB, kStop = 0xFC;
    static constexpr int kKept = 8 * kPulses; // pulses the line goes through
    static constexpr double kTurned = 0.01;   // of the tempo: the last beat has another one
    static constexpr double kOffMs = 1.5;     // the last beat is this far off the line: another tempo too
    static constexpr double kEvenMs = 4;      // its pulses are this near their line, or some were held up
    static constexpr double kWhole = 0.08;    // BPM: a tempo this near a whole one is that one
    static constexpr double kSteady = 0.03;   // BPM: less is the pulses' unevenness

    struct Line
    {
        double period = 0, lastMs = 0; // a pulse's length, and where the last one belongs
    };

    static bool uses(std::span<const std::uint8_t> bytes) noexcept
    {
        const auto s = bytes[0];
        return s == kPulse || s == kStart || s == kContinue || s == kStop || (s == kSongPosition && bytes.size() == 3);
    }
    void forget() noexcept
    {
        kept_ = 0;
        period_ = bpm_ = 0;
        beat_.reset();
    }
    // The next pulse is at the song's place. A device may move its pulses there, so the line starts over from it.
    void begin() noexcept
    {
        next_ = songAt_;
        kept_ = 0;
        beginning_ = true;
    }
    void pulse(double ms) noexcept
    {
        const std::uint32_t place = next_++;
        write_ = (write_ + 1) % at_.size();
        at_[write_] = ms;
        kept_ = std::min(kept_ + 1, kKept);
        const bool known = period_ > 0;
        if (! known && kept_ < kNeeded)
            return;
        if (known && ! beginning_ && place % kPulses != 0)
            return;
        beginning_ = false;
        Line line{period_, ms};
        if (! known || kept_ >= kPulses)
            line = fit(kept_);
        if (kept_ > kPulses)
        {
            const auto recent = fit(kPulses);
            const double middle = (kPulses - 1) / 2.0;
            const double off = (recent.lastMs - recent.period * middle) - (line.lastMs - line.period * middle);
            const bool turned =
                std::fabs(recent.period - line.period) > kTurned * line.period || std::fabs(off) > kOffMs;
            // Only when its pulses are even: a stall that makes some late is no other tempo
            if (turned && worst(recent) < kEvenMs)
            {
                line = recent;
                kept_ = kPulses;
            }
        }
        settle(line, place);
    }
    void settle(const Line& line, std::uint32_t place) noexcept
    {
        period_ = line.period;
        const double bpm = 60000.0 / (kPulses * line.period), whole = std::round(bpm);
        if (std::fabs(bpm - whole) < kWhole)
            bpm_ = whole;
        else if (std::fabs(bpm - bpm_) > kSteady)
            bpm_ = bpm;
        if (! (bpm_ >= OwnClock::kSlowest && bpm_ <= OwnClock::kFastest))
            return beat_.reset();
        const std::uint32_t at = place / kPulses;
        beat_ = ClockBeat{line.lastMs - place % kPulses * line.period, static_cast<int>(at % 4) + 1, at + 1, bpm_};
    }
    // How far the furthest of the last beat's pulses is from a line through them
    double worst(const Line& line) const noexcept
    {
        double most = 0;
        for (int back = 0; back < kPulses; ++back)
            most = std::max(most, std::fabs(from(back) - (line.lastMs - back * line.period)));
        return most;
    }
    // When the pulse `back` before the last one came
    double from(int back) const noexcept
    {
        return at_[(write_ + at_.size() - static_cast<std::size_t>(back)) % at_.size()];
    }
    // The line through the last `n` pulses
    Line fit(int n) const noexcept
    {
        const double last = from(0), middle = (n - 1) / 2.0;
        double mean = 0, up = 0, over = 0;
        for (int back = 0; back < n; ++back)
            mean += (from(back) - last) / n;
        for (int back = 0; back < n; ++back)
        {
            up += (middle - back) * (from(back) - last - mean);
            over += (middle - back) * (middle - back);
        }
        return {up / over, last + mean + up / over * middle};
    }

    std::array<double, kKept> at_{}; // when the last pulses came
    std::size_t write_ = 0;          // the last one's
    int kept_ = 0;
    std::uint32_t next_ = 0, songAt_ = 0; // the next pulse's place in the song, and where Continue goes on
    bool beginning_ = false;              // the next pulse is the first after Start or Continue
    double period_ = 0;                   // a pulse's length in ms, 0 not known
    double bpm_ = 0;
    int port_ = -1;
    double lastMs_ = -1e12;
    std::optional<ClockBeat> beat_;
};
} // namespace app
