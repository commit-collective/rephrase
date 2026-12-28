// Rephrase's own clock: the beats the takes play on while no master gives any, or with SYNC off. It goes on from the
// master's last beat, at its tempo. Plain code with the time passed in, tested on the host (tests/own_clock_test.cpp).
//
// The tempo fader's middle is the tempo the clock took over at, and its ends are RANGE away. The clock never jumps to
// where the fader happens to be: the fader takes hold once it passes the tempo.
#pragma once

#include "engine/Scheduler.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>

namespace app
{
struct ClockBeat
{
    double beatMs = 0;
    int barBeat = 1;             // 1 to 4
    std::uint32_t trackBeat = 1; // from 1, the launch quantize counts the bars from it. 0 when not known
    double bpm = engine::ClockTempo::kStartBpm;
};

class OwnClock
{
public:
    static constexpr std::array<int, 4> kRanges{6, 10, 16, 50}; // percent
    static constexpr int kFaderMax = 1023;
    static constexpr double kBend = 0.03;                  // the tempo's change while NUDGE is held
    static constexpr double kSlowest = 40, kFastest = 300; // BPM, a tempo from outside that makes sense

    bool synced() const noexcept { return synced_; }
    void setSynced(bool on) noexcept { synced_ = on; }
    // Whether the takes play on this clock, not on a master's beats
    bool leads() const noexcept { return leads_; }

    // The master gives beats and SYNC is on: this clock goes on from them when they end
    void follow(const ClockBeat& master) noexcept
    {
        at_ = master;
        if (at_.trackBeat == 0)
            at_.trackBeat = static_cast<std::uint32_t>(at_.barBeat);
        base_ = tempo_ = master.bpm;
        started_ = sourced_ = true;
        leads_ = held_ = tapped_ = false;
        bend_ = 0;
    }
    // Its last beat at `nowMs`
    const ClockBeat& run(double nowMs) noexcept
    {
        if (! started_)
            at_.beatMs = nowMs;
        started_ = leads_ = true;
        const double period = 60000.0 / at_.bpm;
        if (const double gone = std::floor((nowMs - at_.beatMs) / period); gone >= 1)
        {
            const auto beats = static_cast<std::uint32_t>(gone);
            at_.beatMs += gone * period;
            at_.trackBeat += beats;
            at_.barBeat = static_cast<int>((static_cast<std::uint32_t>(at_.barBeat) - 1 + beats) % 4) + 1;
        }
        return at_;
    }

    // Its next beat is the first of a bar, `leadMs` from now, for a playback that starts from silence. Not once its
    // beats were tapped: they are those of the music around it. False then, and while a master leads.
    bool restart(double nowMs, double leadMs) noexcept
    {
        if (! leads_ || tapped_)
            return false;
        run(nowMs);
        at_.beatMs = nowMs + leadMs - 60000.0 / at_.bpm;
        at_.barBeat = 4;
        at_.trackBeat = (at_.trackBeat / kLongestQuantize + 1) * kLongestQuantize;
        return true;
    }

    // The tempo fader at `position`, 0 to kFaderMax, slowest at 0. Kept while a master leads too, for where it is.
    // False when the clock leads and the fader does not hold its tempo yet.
    bool fader(int position, double nowMs) noexcept
    {
        const int before = position_;
        position_ = position;
        if (! leads_)
            return true;
        const double want = faderBpm(position);
        if (! held_)
        {
            const double from = before < 0 ? want : faderBpm(before);
            held_ = (from - tempo_) * (want - tempo_) <= 0 || std::fabs(want - tempo_) < kNear;
        }
        if (held_)
        {
            sourced_ = true;
            setTempo(want, nowMs);
        }
        return held_ || before < 0;
    }
    int range() const noexcept { return kRanges[range_]; }
    // The next RANGE that holds the tempo, or the fader could never pass it. The tempo stays where it is until the
    // fader passes it again. False when no other one does.
    bool nextRange() noexcept
    {
        const std::size_t before = range_;
        do
            range_ = (range_ + 1) % kRanges.size();
        while (range_ != before && std::fabs(tempo_ - base_) > base_ * range() / 100.0 + kNear);
        if (range_ == before)
            return false;
        held_ = false;
        return true;
    }
    // Back to the tempo it took over at
    void reset(double nowMs) noexcept
    {
        if (! leads_)
            return;
        held_ = false;
        setTempo(base_, nowMs);
    }
    // A tempo tapped by hand, with its last beat: the fader's middle from now on
    void tapped(double bpm, double beatMs, int barBeat, double nowMs) noexcept
    {
        run(nowMs);
        base_ = tempo_ = std::clamp(bpm, kSlowest, kFastest);
        sourced_ = tapped_ = true;
        held_ = false;
        bend_ = 0;
        at_.bpm = tempo_;
        at_.beatMs = beatMs;
        while (at_.barBeat != barBeat) // never back, for the launches that count the bars
        {
            at_.barBeat = at_.barBeat % 4 + 1;
            ++at_.trackBeat;
        }
    }
    bool atReset() const noexcept { return tempo_ == base_; }
    double tempo() const noexcept { return tempo_; }
    // NUDGE held: 1 runs ahead, -1 falls back, 0 lets go
    void nudge(int direction, double nowMs) noexcept
    {
        bend_ = leads_ ? direction : 0;
        setTempo(tempo_, nowMs);
    }
    // A loaded session's tempo, for a clock no master and no fader has set yet
    void offer(double bpm, double nowMs) noexcept
    {
        if (sourced_ || ! (bpm >= kSlowest && bpm <= kFastest))
            return;
        base_ = bpm;
        setTempo(base_, nowMs);
    }

private:
    static constexpr double kNear = 0.15;          // BPM: the fader is at the tempo
    static constexpr int kMiddle = 512, kRest = 8; // the fader's middle, and how far around it counts as it

    static constexpr std::uint32_t kLongestQuantize = 16; // beats, LAUNCH QUANTIZE's most

    // The fader's tempo to a tenth of a BPM, as the header shows it, so its noise at rest changes nothing
    double faderBpm(int position) const noexcept
    {
        const int off = position - kMiddle;
        if (std::abs(off) <= kRest)
            return base_;
        const double reach = off < 0 ? kMiddle - kRest : kFaderMax - kMiddle - kRest;
        const double part = (off < 0 ? off + kRest : off - kRest) / reach;
        return std::round(base_ * (1 + part * range() / 100.0) * 10) / 10;
    }
    // A new tempo from now: the place in the beat stays
    void setTempo(double bpm, double nowMs) noexcept
    {
        tempo_ = bpm;
        const double bent = bpm * (1 + bend_ * kBend);
        if (started_)
            at_.beatMs = nowMs - (nowMs - at_.beatMs) * at_.bpm / bent;
        at_.bpm = bent;
    }

    ClockBeat at_;
    double base_ = engine::ClockTempo::kStartBpm;  // the fader's middle
    double tempo_ = engine::ClockTempo::kStartBpm; // without NUDGE
    std::size_t range_ = 1;
    int position_ = -1; // the fader's, -1 before it first moves
    int bend_ = 0;
    bool synced_ = true, leads_ = false, started_ = false;
    bool held_ = false;    // the fader sets the tempo
    bool sourced_ = false; // a master, the fader or a tap gave it a tempo
    bool tapped_ = false;  // its beats were tapped, and no master led since
};
} // namespace app
