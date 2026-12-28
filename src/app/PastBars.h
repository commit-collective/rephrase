// The input's last bars, for SAMPLING: each one from its own downbeat, though the tempo moves, and the ones chosen to
// be kept. Plain code with the time passed in, tested on the host (tests/past_bars_test.cpp).
#pragma once

#include "app/Timeline.h"
#include "engine/BeatGrid.h"
#include "gui/screens/home/HomeView.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <optional>

namespace app
{
class PastBars
{
public:
    struct Input
    {
        double nowMs = 0;
        int source = 0;    // what the takes are cut from: another one starts anew
        MasterClock clock; // the input's beats
        std::uint32_t trackBeat = 0, loopBeats = 0, loopFirst = 0;
        int deck = 0;
        std::uint64_t track = 0;
        double positionMs = -1, rate = 1; // where the deck is in its track, negative when not known
        std::int64_t columns = 0;         // the waveform's columns so far
        int lengthBeats = 4;              // a take's
    };
    // Every frame, whatever shows: the bars are there when SAMPLING is opened
    void follow(const Input& in);

    // A bar is touched, 0 to 7 as shown: the take's length from that bar on is chosen, no later than the last whole
    // bar. A chosen one lets go. False when there is nothing to choose there.
    bool touch(int bar);
    void letGo() noexcept { chosen_ = -1; }
    bool chosen() const noexcept { return chosen_ >= 0; }

    // The chosen beats, as they were heard: at the tempo they had, whatever it is now
    struct Span
    {
        double startMs = 0, endMs = 0;
        double lastMs = 0; // the input's last beat, `after` beats after their end
        int after = 0;
        int beats = 0;
        int barBeat = 0;                                         // the first one's
        std::array<std::uint32_t, engine::kLongestTake> track{}; // each one's in the track, 0 when not known
    };
    std::optional<Span> span() const noexcept;

    // The deck jumped in its track here: its file does not tell what it played before. 0 when it did not.
    double brokenMs() const noexcept { return brokenMs_; }

    // The bars as shown. Their waveform is `track`'s when given, else `heard`'s, none without either.
    void fill(gui::home::CaptureView& v, const WaveHistory* heard, const prolink::TrackWave* track) const;

private:
    struct Bar
    {
        double startMs = 0;
        double column = 0;                // of the waveform, where it starts
        double positionMs = -1, rate = 1; // in the track
    };
    struct Heard // a beat
    {
        double ms = 0, bpm = 0;
        std::uint32_t track = 0;
    };
    static constexpr int kHeld = 12, kShown = gui::home::CaptureView::kBars;
    static constexpr std::int64_t kHeardBeats = std::int64_t{4} * kHeld;

    void clear() noexcept;
    void beat(const Input& in);
    void hear(const Input& in, std::int64_t k) noexcept;
    void looped(const Input& in) noexcept;
    void place(std::int64_t bar, double startMs);
    void choose() noexcept;
    const Bar& at(std::int64_t bar) const noexcept { return bars_[static_cast<std::size_t>(bar % kHeld)]; }
    Heard& heard(std::int64_t beat) noexcept { return beats_[static_cast<std::size_t>(beat % kHeardBeats)]; }
    const Heard& heard(std::int64_t beat) const noexcept
    {
        return beats_[static_cast<std::size_t>(beat % kHeardBeats)];
    }
    // The first bar a range of `beats` may start in: the oldest one shown, but for a range longer than those
    std::int64_t oldest(int beats) const noexcept { return bar_ - std::max(kShown - 1, beats / 4); }
    double msPerBeat() const noexcept { return 60000.0 / in_.clock.bpm; }

    Input in_; // the last frame's
    bool running_ = false;
    std::int64_t beat_ = 0; // the last packet's, counted from the first bar's downbeat
    double position_ = 0;   // now, in beats
    double sinceMs_ = 0;    // when the first beat came
    std::int64_t bar_ = 0;  // the one that plays. It never goes back
    std::array<Bar, kHeld> bars_{};
    std::array<Heard, kHeardBeats> beats_{};
    double brokenMs_ = 0;
    std::int64_t chosen_ = -1, touched_ = 0; // the chosen range's first beat, and the bar it was touched on
    int length_ = 0;                         // and its beats
    std::int64_t latest_ = 0;                // where it could end at most, when it was touched
};
} // namespace app
