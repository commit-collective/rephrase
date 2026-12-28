// The followed deck's beats in LINE IN's frames: where its next boundary falls, how long a take is, and which beat of
// a take a beat of the deck is. Plain code with the frames passed in (tests/takes_test.cpp).
//
// The deck's last beat (a beat packet is sent on the beat) is the anchor. The beats after it follow at its tempo
// until the next packet moves the anchor. A beat knows its place in the bar (1 to 4) and, when the deck's status
// says it, its number in the track, counted from 1.
#pragma once

#include <cstdint>
#include <optional>

namespace engine
{
inline constexpr int kLongestTake = 32; // beats

// How much slower or faster than recorded audio may play to follow the master. Wider than any two tempos the clocks
// give, so that everything on MAIN always keeps to one tempo.
inline constexpr double kSlowestRate = 1.0 / 16;
inline constexpr int kFastestRate = 16;

struct Beat
{
    double frame = 0;
    int barBeat = 0;             // 1 to 4
    std::uint32_t trackBeat = 0; // from 1, 0 when not known
};

struct Grid
{
    bool valid = false; // the deck plays and its beats come
    Beat anchor;
    double framesPerBeat = 0;
    // The deck's loop: its length in beats and its first beat in the track, 0 when not known.
    std::uint32_t loopBeats = 0, loopFirst = 0;
    // A frame the loop starts on, when it is MAIN's own (engine/Looper.h): the deck's beats run on under that one
    std::optional<double> loopAt;
    bool loopWaits = false; // it has not played yet: nothing starts before loopAt
    // When the anchor's beat packet came, in ns, 0 when not known. A packet sent again keeps it, while its frame is
    // estimated again from the audio clock.
    std::int64_t packetNs = 0;
    int deck = 0; // the player the beats come from
    // The track it plays: who has it, the slot and its id, as the app makes them one number. 0 when not known.
    std::uint64_t track = 0;

    // The beat k beats after the anchor (k may be negative). In a loop of known place the track beat wraps.
    Beat beatAt(std::int64_t k) const noexcept;
};

double framesPerBeat(double bpm, double rate) noexcept;

// A take's length: the deck's loop when it is 2, 4, 8, 16 or 32 beats, else the DJ's length.
int takeBeats(std::uint32_t loopBeats, int chosenBeats) noexcept;

// Whether a take may start on this beat. A grid of 1, 2 or 4 beats counts in the bar. A grid of 8 or 16 counts bars
// in the track when its beat number is known, else every bar. In a loop of known place, only its first beat.
bool startsTake(const Beat& b, int gridBeats, std::uint32_t loopBeats, std::uint32_t loopFirst) noexcept;

// The first beat at or after `frame` that may start a take, within 64 beats. None when the grid is not valid.
std::optional<Beat> nextStart(const Grid& g, double frame, int gridBeats) noexcept;

// The last beat at or before `frame` that may start a take, within 64 beats: where a retro take ends.
std::optional<Beat> lastStart(const Grid& g, double frame, int gridBeats) noexcept;

// The beats a retro take is asked for, when they are not those that ended on the last boundary: from when the first one
// played to when the last one ended. The tempo may have moved since, and within them.
struct RetroSpan
{
    Beat start;
    double endFrame = 0;
    int beats = 0;
    double lastFrame = 0; // the input's last beat, `after` beats after their end
    int after = 0;
};

// The `beats` a retro take is made of. The first one is `beats` before their end, at the grid's tempo.
struct RetroBeats
{
    std::int64_t first = 0; // counted from the grid's anchor, as Grid::beatAt does
    Beat start;
    double endFrame = 0;
};

// The `beats` that ended on the last boundary at or before `frame`. None when the grid is not valid.
std::optional<RetroBeats> retroBeats(const Grid& g, double frame, int gridBeats, int beats) noexcept;

// The beat of a take that a beat of the deck falls on: a take of `beats` that started on `start`. From the track's
// beat numbers when both are known. Else the take's beat nearest to `nearBeat` (where it plays now, 0 to beats) that
// has the same place in the bar.
int takeBeatOf(const Beat& deck, const Beat& start, int beats, double nearBeat) noexcept;
} // namespace engine
