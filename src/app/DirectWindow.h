// The window SAMPLING opens on a deck's track: the beats a pad takes, at once and whether they have
// played or not. It goes with the deck a length at a time, until it is moved. Plain code, tested on the host
// (tests/direct_window_test.cpp).
#pragma once

#include "link/Analysis.h"
#include "link/Titles.h"

#include <cstdint>
#include <optional>
#include <span>

namespace app
{
// The place in a track, in beats from 1 as its grid counts them, at `ms` of it, and the other way round. Before the
// first beat and past the last one it goes on at their tempo. The grid is not empty and its tempos are not 0.
double beatAt(std::span<const prolink::GridBeat> grid, double ms) noexcept;
double msAt(std::span<const prolink::GridBeat> grid, double beat) noexcept;
// Where beat `beat` is in its bar, from 0 up to 4
double barPhase(std::span<const prolink::GridBeat> grid, double beat) noexcept;

// The loop a deck goes round, in ms of its track
struct LoopSpan
{
    double fromMs = 0, toMs = 0;
    double at(double ms) const noexcept; // where the deck is when it would be at `ms` without the loop
};
// None when the deck is not in it, on beat `trackBeat`, or when it is longer than `longestMs`
std::optional<LoopSpan> loopSpan(std::span<const prolink::GridBeat> grid, std::uint32_t loopFirst,
                                 std::uint32_t loopBeats, std::uint32_t trackBeat, double longestMs) noexcept;

class DirectWindow
{
public:
    struct Input
    {
        prolink::TrackKey track;
        std::span<const prolink::GridBeat> grid;
        double now = 0;              // the deck's place, in beats of the track
        int length = 4;              // beats
        int loopFirst = 0, loop = 0; // the loop LENGTH learns, none when 0
        double longestMs = 0;        // a take's
        bool still = false;          // no deck plays the track: it stays where it was moved, from the first bar on
    };
    // Called every frame while the page shows and the track can be read
    void follow(const Input& in);
    void close() noexcept { on_ = pinned_ = false; }

    bool on() const noexcept { return on_; } // a pad takes it
    bool pinned() const noexcept { return on_ && pinned_; }
    int first() const noexcept { return first_; } // its first beat, from 1
    int beats() const noexcept { return beats_; }
    int fromBarOne() const noexcept { return first_ - barOne_; } // its first beat, in beats after the first bar's
    double now() const noexcept { return now_; }
    double centre() const noexcept { return pinned() ? first_ + beats_ / 2.0 : now_; } // of what shows round it

    // Moves it by this many beats. The windows after it are counted from where it is then.
    void move(int beats) noexcept;
    // The same by whole steps of `beats`, as many of these as stay inside the track
    void jump(int steps, int beats) noexcept;
    // To the one that holds this beat of the track. The one the deck is in goes with it again.
    void pick(double beat) noexcept;
    void release() noexcept { pinned_ = false; } // back to the deck

    // Where PHONES are in a track that no deck plays
    void playing(double beat) noexcept { now_ = beat; }

private:
    int blockOf(double beat, int from) const noexcept;
    int held(int first) const noexcept; // inside the track

    bool on_ = false, pinned_ = false;
    prolink::TrackKey track_;
    int first_ = 1, beats_ = 4, last_ = 1; // the grid's last beat
    int origin_ = 1;                       // the windows are counted from this beat, both ways
    int barOne_ = 1;                       // the track's first bar starts on it
    double now_ = 0;
};

// Where PHONES are in a window that was moved, or in one of a track that no deck plays: they go round it with the
// track's bars on a clock's, or at the track's own tempo when there is no clock.
class WindowRound
{
public:
    struct Clock
    {
        bool valid = false;
        double beat = 0; // since the start of its bar
        double bpm = 0;
        bool halfDouble = false; // TEMPO MATCH HALF/DOUBLE
    };
    struct Place
    {
        double beat = 1, speed = 1; // of the track, and ms of it in a ms of time
    };
    Place at(std::span<const prolink::GridBeat> grid, int first, int beats, const Clock& clock, double nowMs) noexcept;
    void stop() noexcept { lastMs_ = -1; } // it starts from the window's first beat again

private:
    double into_ = 0, lastMs_ = -1;
};
} // namespace app
