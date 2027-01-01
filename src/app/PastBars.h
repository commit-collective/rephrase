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
        int lengthBeats = 4; // a take's
        int windowGrid = 0;  // GRID for a window on them, 0 for none: then only what is touched is chosen
        double sinceLoop =
            -1;            // beats since the loop that sets the length came round, and the window ends there. -1: none
        double heldMs = 0; // a window starts no earlier: the audio before it is gone
    };
    // Every frame, whatever shows: the bars are there when SAMPLING is opened
    void follow(const Input& in);

    // The bar at a place is touched, in beats from now: the take's length from that bar on is chosen, no later than the
    // last whole bar. A chosen one lets go. False when there is nothing to choose there.
    bool touch(double beats);
    // The take's length up to the last whole bar is chosen. False when that has not played.
    bool last();
    void letGo() noexcept
    {
        chosen_ = -1;
        pinned_ = false;
    }
    bool chosen() const noexcept { return chosen_ >= 0; }

    // The window, as DirectWindow is one on a deck's track: the take's length up to the last boundary of GRID that
    // played, or the loop's last round, until it is moved. It goes with the input again once it is back there, or when
    // its audio is gone.
    bool windowed() const noexcept { return in_.windowGrid > 0; }
    bool pinned() const noexcept { return pinned_; }
    void release() noexcept;
    void move(int beats) noexcept;    // as far as there is audio
    void pick(double beats) noexcept; // from the bar there on, in beats from now
    int beatsBack() const noexcept;   // from its end to the last boundary
    int beats() const noexcept { return length_; }
    double playing() const noexcept; // where something that goes round it with the input's beat is, in beats from now
    double turnMs() const noexcept;  // and when it last was at its start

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
    // Since when the input plays on without a stop or a jump. None without beats
    std::optional<double> steadyMs() const noexcept
    {
        return running_ ? std::optional(std::max(sinceMs_, brokenMs_)) : std::nullopt;
    }

    // Whether there are beats, and what is chosen
    void fill(gui::home::CaptureView& v) const;

private:
    struct Bar
    {
        double startMs = 0;
    };
    struct Heard // a beat
    {
        double ms = 0, bpm = 0;
        std::uint32_t track = 0;
    };
    static constexpr int kHeld = 20, kShown = gui::home::CaptureView::kBackBars;
    static constexpr std::int64_t kHeardBeats = std::int64_t{4} * kHeld;

    void clear() noexcept;
    void beat(const Input& in);
    void hear(const Input& in, std::int64_t k) noexcept;
    void looped(const Input& in) noexcept;
    void place(std::int64_t bar, double startMs);
    bool choose(std::int64_t bar) noexcept;
    void choose() noexcept;
    void followWindow() noexcept;
    void pinAt(std::int64_t first) noexcept;
    std::int64_t boundary() const noexcept; // the last one that played
    std::int64_t oldestBeat() const noexcept;
    double msOf(std::int64_t beat) const noexcept;
    const Bar& at(std::int64_t bar) const noexcept { return bars_[static_cast<std::size_t>(bar % kHeld)]; }
    Heard& heard(std::int64_t beat) noexcept { return beats_[static_cast<std::size_t>(beat % kHeardBeats)]; }
    const Heard& heard(std::int64_t beat) const noexcept
    {
        return beats_[static_cast<std::size_t>(beat % kHeardBeats)];
    }
    // The first bar a range of `beats` may start in: the oldest one shown, but for a range longer than those
    std::int64_t oldest(int beats) const noexcept { return bar_ - std::max(kShown, beats / 4); }
    double msPerBeat() const noexcept { return 60000.0 / in_.clock.bpm; }

    Input in_; // the last frame's
    bool running_ = false;
    std::int64_t beat_ = 0;  // the last packet's, counted from the first bar's downbeat
    double position_ = 0;    // now, in beats
    double sinceMs_ = 0;     // when the first beat came
    std::int64_t first_ = 0; // and which it was
    std::int64_t bar_ = 0;   // the one that plays. It never goes back
    std::array<Bar, kHeld> bars_{};
    std::array<Heard, kHeardBeats> beats_{};
    double brokenMs_ = 0;
    std::int64_t chosen_ = -1, touched_ = 0; // the chosen range's first beat, and the bar it was touched on
    int length_ = 0;                         // and its beats
    std::int64_t latest_ = 0;                // where it could end at most, when it was touched
    bool pinned_ = false;                    // the window was moved
};
} // namespace app
