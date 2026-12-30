// The loop on MAIN: the beats MAIN just played, held and gone round while the takes run on unheard underneath, so
// letting go comes back to them in time. Plain code for the audio thread, tested on the host (tests/looper_test.cpp).
//
// MAIN is always recorded, dry, before its effect. Taking a loop holds what was recorded and starts another recording
// in the second storage, so a loop can play for as long as it likes and nothing is copied. MAIN goes on into the held
// one too, up to where that would cost the loop's own round, so every other part of the round can be had without
// letting go.
//
// MAIN's beats are counted in rounds of 16, from where it started or from the last snapshot or drop. A loop is a part
// of a round, from its IN to its OUT. One that has played already goes round at once, else it waits for its OUT, with
// the loop before it still going round when there is one.
// Lengths are whole eighths of a beat and an IN is always on a beat, counted on the master's beats. A new loop plays
// the place that falls on the master's beat now, so it is in time from its first frame, wherever in it that is. One
// that is changed goes on from the beat it was playing, so a longer one runs on into its new beats, recorded by then.
//
// CUE uses a second one, after MAIN's effect: it holds the whole sequence MAIN plays, which goes on for the room while
// what the DJ does is only heard in PHONES (engine/Engine.h).
#pragma once

#include "base/BeatPoint.h"
#include "engine/BeatGrid.h"
#include "engine/BeatMarks.h"
#include "engine/CaptureRing.h"
#include "engine/Effects.h"

#include <array>
#include <cstddef>
#include <cstdint>

namespace engine
{
inline constexpr int kLoopUnitsPerBeat = 8;
inline constexpr int kLoopBarUnits = 4 * kLoopUnitsPerBeat;
inline constexpr int kLoopRoundBeats = base::kRoundBeats;
inline constexpr int kLoopRoundUnits = kLoopRoundBeats * kLoopUnitsPerBeat; // the longest loop too

// A loop as a snapshot keeps it, never its audio: how long, and where in the round it starts, in eighths of a beat
struct LoopSpec
{
    int length = 0; // 0 for none
    int start = 0;

    bool on() const noexcept { return length > 0; }
    // What it holds is a loop there can be: whole beats or a half, a quarter or an eighth of one, from a beat,
    // inside a round. Or none
    bool valid() const noexcept
    {
        if (length == 0)
            return start == 0;
        const bool whole = length > 0 && length % kLoopUnitsPerBeat == 0;
        return (whole || length == 1 || length == 2 || length == 4) && start >= 0 && start % kLoopUnitsPerBeat == 0 &&
               length <= kLoopRoundUnits - start;
    }
    bool operator==(const LoopSpec&) const = default;
};

struct LoopState
{
    LoopSpec spec;      // the loop that plays or waits
    LoopSpec next;      // the one it becomes once that has played, or none
    bool waits = false; // for its OUT
    float progress = 0; // the place it plays, 0 to 1 of it
    float beat = 0;     // where MAIN is in the round, loop or not: 0 to kLoopRoundBeats

    const LoopSpec& asked() const noexcept { return next.on() ? next : spec; }
};

class Looper
{
public:
    // The recording holds this many beats: a round, and the one before it
    static constexpr int kBeats = 2 * kLoopRoundBeats;
    static constexpr int kFade = 128; // frames from one sound to the other

    // Two storages of 2 * frames floats each. [message] before the audio starts.
    void attach(float* a, float* b, std::size_t frames) noexcept;

    // MAIN starts playing here: the round does too, with the bar it is in
    void begin() noexcept;
    // The loop becomes this one, or none. While one plays, it changes at once when the held recording has it, else as
    // soon as it has played.
    void set(const LoopSpec& to) noexcept;
    // Loops the last `length` units, from a beat, or less when the storage holds less at this tempo. What played
    // before changed() is no part of it: it waits until that many came after. Asked again while it waits, it follows
    // what changed meanwhile. The rounds have no say in it.
    void hold(int length) noexcept;
    void changed() noexcept { settled_ = unit_; } // what plays from here on is not what played before
    void countAs(const Looper& other) noexcept;   // its round is that one's, on the same clock
    // At the frame new takes come on MAIN: the round starts there, the loop before is gone, and one asked for is taken
    // once its part of them has played. The takes' first frame is whole, even when there was no time to end the loop
    // before it.
    // `early`: beats before that round starts, for takes that did not wait for it.
    void land(const LoopSpec& next, double early = 0) noexcept;

    // At the frame the takes underneath come back, whole. The round goes on
    void letGo() noexcept;

    // MAIN's next n frames, replaced by the loop while there is one. `clock` is the first one's beat. Not `heard`
    // (paused): the loop runs on in silence. land() or letGo() comes `toLand` frames from the first one, and the loop
    // is over by then, so its next time round is not heard with the takes that come.
    void process(float* left, float* right, int n, const FxClock& clock, bool heard, std::int64_t toLand) noexcept;

    LoopState state() const noexcept;
    double roundBeat() const noexcept; // where MAIN's next frame is in the round, as LoopState::beat
    // The frames from the next one of MAIN to where the loop starts, or started
    double framesToStart() const noexcept;
    double beatsToOut() const noexcept; // to the end of one that waits
    // A loop's length in beats, 0 for none or for one that is not whole beats
    static int wholeBeats(const LoopSpec& s) noexcept
    {
        return s.length % kLoopUnitsPerBeat == 0 ? s.length / kLoopUnitsPerBeat : 0;
    }

private:
    // What is heard: MAIN as it comes, or the held recording from a frame of it on
    struct Voice
    {
        bool loop = false;
        double at = 0;
        bool was = false; // in the recording held before
    };
    static constexpr int kRun = 64;
    static constexpr double kRounding = 1e-6; // units, far less than a frame

    void follow(const FxClock& clock) noexcept;
    bool take(std::int64_t& start, int length, int n) noexcept;
    void grow(const float* left, const float* right, int n) noexcept;
    bool change() noexcept;
    void changeTo(std::int64_t start, double from) noexcept;
    std::int64_t turnFor(std::int64_t start, int length, double from) const noexcept;
    bool runsOn(std::int64_t start, int length) const noexcept;
    double soon() const noexcept { return unit_ + kFade * perFrame_ + kRounding; } // where a change now is whole
    void record(const float* left, const float* right, int n) noexcept;
    std::int64_t beatHere() const noexcept;
    std::int64_t inRound(std::int64_t unit) const noexcept;
    void wait(std::int64_t start, int length) noexcept;
    bool recorded(std::int64_t start) const noexcept;
    bool fits(std::int64_t start, int length) const noexcept;
    BeatMarks::Place placeOf(double unit) const noexcept; // in the held recording
    double phase() const noexcept;
    void switchTo(Voice next, bool whole) noexcept;
    void read(Voice& v, int n, double rate, float* out) const noexcept;
    void run(float* left, float* right, int n, double rate) noexcept;

    std::array<float*, 2> storage_{};
    std::size_t frames_ = 0;
    int recording_ = 0; // which storage
    CaptureRing ring_, held_, was_;
    bool filling_ = false; // a loop is taken just before its end, to go round on it: the recording runs on to there
    bool grows_ = false;   // MAIN goes on into the held recording

    double unit_ = 0;         // the master's place, in units since the start: a bar's first is a multiple of a bar
    std::int64_t origin_ = 0; // where a round starts
    double perFrame_ = 0;     // units in a frame
    double settled_ = 0;      // where what plays last changed
    BeatMarks marks_, heldMarks_;
    BeatMarks::Place anchor_;  // the held recording's end when it was taken
    double anchorUnit_ = 0;    // the unit there
    std::int64_t heldEnd_ = 0; // the last whole unit it has
    double begin_ = 0;         // the loop is first heard there

    int length_ = 0; // units, 0 for no loop
    std::int64_t start_ = 0;
    std::int64_t turn_ = 0;     // where on the master's beats it came to its start, whole beats from start_
    std::int64_t wasStart_ = 0; // the loop before one that runs on into beats still to be recorded
    int wasLength_ = 0;
    bool waits_ = false; // it is asked for, and not taken yet
    LoopSpec next_;      // what the loop that plays becomes, or none
    std::int64_t nextStart_ = 0;

    Voice now_, before_;
    int fade_ = 0;       // frames left
    float from_ = 1;     // before_'s gain at the fade's start
    bool whole_ = false; // now_ comes in at once, and before_ alone fades
};
} // namespace engine
