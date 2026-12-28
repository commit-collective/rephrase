// A take's own sound: its LEVEL, PITCH and FILTER, set from the knobs in performing mode and kept with the take.
// Every control is smoothed, so turning a knob never clicks. Plain code for the audio thread, no allocation, tested on
// the host (tests/take_voice_test.cpp). Takes.cpp runs it on each playing take.
//
// PITCH is a pitch shift, not a change of speed: the take keeps its length and its phase on the master's bars. Two
// grains read the take's own buffer at the pitch's ratio, each anchored where the take plays now when it starts, half
// a grain apart and crossfaded with triangular windows that add up to one. Since every grain starts on the take's
// own position, the shift never drifts from the loop, and there is no latency and no input buffer: the take is
// already in memory. At pitch 0 it reads the take as it is.
// FILTER is a DJ filter: a state-variable filter (Simper's trapezoidal SVF), low-pass to the left, high-pass to the
// right, and the take as it is in the middle, blended in over the first steps so the centre is exactly flat.
#pragma once

#include "base/SliceCut.h"
#include "engine/Effects.h"
#include "engine/Groove.h"
#include "engine/Stems.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <iterator>

namespace engine
{
// WARP: how a take follows a tempo other than its own. REPITCH reads it faster or slower, like a record. SLICE plays
// each slice of it at its own speed from its marker, so its pitch stays.
enum class Warp : std::uint8_t
{
    Repitch,
    Slice,
};
// SLICE GAP: what a slice plays when it ends before the next marker, on a master slower than the take
enum class SliceGap : std::uint8_t
{
    Silence,  // nothing until the next marker
    Loop,     // the slice again from its top
    PingPong, // the slice backward from its end, then forward
};
// How a take warps, each take's own. The settings hold a new take's.
struct TakeWarp
{
    Warp mode = Warp::Repitch;
    int markerQuarters = 2; // MARKER: a slice every 1, 2 or 4 quarter beats
    SliceGap gap = SliceGap::Silence;
    bool operator==(const TakeWarp&) const = default;
};
inline constexpr int kMarkerQuarters[] = {1, 2, 4};
inline constexpr bool isMarker(int quarters) noexcept // STEP's sizes too
{
    return std::find(std::begin(kMarkerQuarters), std::end(kMarkerQuarters), quarters) != std::end(kMarkerQuarters);
}

// What the knobs set, as stored with the take.
struct TakeControls
{
    static constexpr int kLevelOff = -400; // the lowest LEVEL step: silent
    int level10 = 0;                       // LEVEL in tenths of a dB, kLevelOff to +60
    int cents = 0;                         // PITCH in cents
    int filter = 0;                        // -20 (low-pass, closed) to +20 (high-pass, closed), 0 flat
    int start16 = 0;        // where its loop starts in the take, in sixteenths of a beat: a multiple of its LENGTH
    int lengthQuarters = 0; // its loop in quarter beats, 1 up to its beats x 4. 0: all of it
    int position = 0;       // POSITION: its audio moved inside its loop, in frames, later when positive
    TakeWarp warp;
    int stepQuarters = 0;       // STEP: what its groove rearranges, in quarter beats. 0: as long as MARKER
    Groove groove{};            // its steps rearranged, on SLICE and on REPITCH
    FxSlots fx{};               // its effects, one after the other
    StemMask stems = kAllStems; // the stems it plays, once it is split
    int stepSize() const noexcept { return stepQuarters > 0 ? stepQuarters : warp.markerQuarters; }
    bool operator==(const TakeControls&) const = default;
};
// A new take's controls: every knob at rest, its warp as the settings say
inline TakeControls freshControls(const TakeWarp& warp) noexcept
{
    TakeControls c;
    c.warp = warp;
    return c;
}

// The engine's limits on what the knobs set. The knobs' table (app/Params.h) takes them as its ranges.
inline constexpr int kLevelMax10 = 60; // LEVEL's top, +6 dB
inline constexpr int kCentsMax = 2400; // PITCH's reach either way
inline constexpr int kFilterSteps = 20;
inline constexpr int kPositionMax = 22050; // POSITION's reach either way, in frames: half a second at 44.1 kHz

// `x` around a round of `n` frames, in [0, n), in one go however far out it is
inline double wrapAround(double x, double n) noexcept
{
    if (x >= n || x < 0)
    {
        x = std::fmod(x, n);
        if (x < 0)
            x += n;
    }
    return x < n ? x : 0;
}

// Whether a take of `length` frames is one of `beats` beats of `framesPerBeat`, to a frame. A cut makes it so, and a
// damaged session may not.
inline bool timingFits(std::uint32_t length, int beats, double framesPerBeat) noexcept
{
    return length > 0 && beats > 0 && std::fabs(beats * framesPerBeat - length) <= 1;
}

// The controls of a take counted in other beats: a take of `from` beats now counted as `to` (HALF/DOUBLE), so START and
// LENGTH keep the same audio. A quarter beat halved stays a quarter, and START then keeps to its slices. Rescale from
// the count they were set in, never from an earlier rescale, so a round trip gives them back.
inline TakeControls rescaleControls(TakeControls c, int from, int to) noexcept
{
    if (from <= 0 || to <= 0 || from == to)
        return c;
    c.start16 = c.start16 * to / from;
    if (c.lengthQuarters > 0)
    {
        c.lengthQuarters = std::max(c.lengthQuarters * to / from, 1);
        const int slice = c.lengthQuarters * 4;
        c.start16 = c.start16 / slice * slice;
    }
    return c;
}
// Knobs turned in `nowBeats` that the take keeps as set in `setBeats`: START and LENGTH left as shown keep their
// values from the count they were set in, so a rescale's rounding is never written back.
struct KeptControls
{
    TakeControls controls;
    int beats = 0;
};
inline KeptControls keepControls(const TakeControls& set, int setBeats, const TakeControls& wanted,
                                 int nowBeats) noexcept
{
    const TakeControls shown = rescaleControls(set, setBeats, nowBeats);
    if (setBeats <= 0 || wanted.start16 != shown.start16 || wanted.lengthQuarters != shown.lengthQuarters)
        return {wanted, nowBeats};
    TakeControls c = wanted;
    c.start16 = set.start16;
    c.lengthQuarters = set.lengthQuarters;
    return {c, setBeats};
}
// One step of a control's ease toward its target. It lands on the target once close, or once a step is too small to
// move the float, so a control left alone settles exactly where it was set.
inline void easeToward(float& value, float target, float k) noexcept
{
    const float next = value + (target - value) * k;
    value = next == value || std::fabs(next - target) < 1e-5f ? target : next;
}

inline constexpr int kGrainFrames = 2048; // 46 ms at 44.1 kHz

// LEVEL's gain, from tenths of a dB
inline float levelGain(int tenths) noexcept
{
    return tenths <= TakeControls::kLevelOff ? 0.0f : std::pow(10.0f, static_cast<float>(tenths) / 200.0f);
}
inline float pitchRatio(float semitones) noexcept
{
    return std::exp2(semitones / 12.0f);
}

// The take's frames, stereo interleaved, one round of `frames` that loops on itself. With `stems` (engine/Stems.h) it
// plays them and its own audio as `mix` says.
struct TakeAudio
{
    const float* buffer = nullptr;
    std::uint32_t frames = 0;
    const float* stems = nullptr;
    const StemMix* mix = nullptr;

    // Linear between frames, `pos` already in [0, frames).
    void read(float pos, float& l, float& r) const noexcept
    {
        const auto i0 = static_cast<std::uint32_t>(pos);
        const float frac = pos - static_cast<float>(i0);
        const std::uint32_t i1 = i0 + 1 >= frames ? 0 : i0 + 1;
        if (stems != nullptr)
        {
            mix->mix(stems + kStemChannels * i0, stems + kStemChannels * i1, frac, l, r);
            const float whole = mix->whole();
            if (whole == 0)
                return;
            l += whole * (buffer[2 * i0] + (buffer[2 * i1] - buffer[2 * i0]) * frac);
            r += whole * (buffer[2 * i0 + 1] + (buffer[2 * i1 + 1] - buffer[2 * i0 + 1]) * frac);
            return;
        }
        l = buffer[2 * i0] + (buffer[2 * i1] - buffer[2 * i0]) * frac;
        r = buffer[2 * i0 + 1] + (buffer[2 * i1 + 1] - buffer[2 * i0 + 1]) * frac;
    }
};

// The round a take plays: `loop` frames from `start` in its frames, around all of them. `loop` need not be whole: a
// round of a quarter beat is as long as the beat says. A round shorter than the take blends what comes just before its
// start into its last kLoopSeam frames, so its end leads into its top without a click, and its top, often a hit, is
// kept as it is.
inline constexpr std::uint32_t kLoopSeam = 128;
struct TakeLoop
{
    TakeAudio audio;
    std::uint32_t start = 0;
    float loop = 0;

    // `pos` in [0, loop).
    void read(float pos, float& l, float& r) const noexcept
    {
        audio.read(around(static_cast<float>(start) + pos), l, r);
        const float seam = std::min(static_cast<float>(kLoopSeam), loop / 2);
        if (loop + 1 < static_cast<float>(audio.frames) && pos >= loop - seam)
        {
            float l2, r2;
            audio.read(around(static_cast<float>(start + audio.frames) - (loop - pos)), l2, r2);
            const float w = (loop - pos) / seam; // the round's own sound goes out
            l = l * w + l2 * (1 - w);
            r = r * w + r2 * (1 - w);
        }
    }
    float around(float pos) const noexcept
    {
        const auto n = static_cast<float>(audio.frames);
        return pos >= n ? std::fmod(pos, n) : pos;
    }
};

// A take read faster than it was cut would fold its highs back into the band. Read that fast, the voice reads two
// times a frame, or four above twice the speed, evenly through the frame's step, through a fourth-order low-pass at
// 0.42 of the output's rate, and keeps the first. It fades in and out over kFadeFrames, so it never cuts to the dry
// read. Faster than four times, the highs still fold.
class AntiAlias
{
public:
    void reset() noexcept
    {
        on_ = false;
        fade_ = 0;
    }
    bool active() const noexcept { return on_ || fade_ > 0; }
    int reads() const noexcept { return reads_; }
    // `step`: the take's frames a frame, negative read backward. On above kOn, off below kOff, so a rate near the line
    // does not flap. Above twice the speed it reads four times a frame, from its last output, so the change does not
    // step.
    void engage(float step) noexcept
    {
        step = std::fabs(step);
        if (! on_ && step > kOn)
        {
            fresh_ = ! active();
            on_ = true;
        }
        else if (on_ && step < kOff)
            on_ = false;
        const int want = step > 2.05f ? 4 : step < 1.95f ? 2 : reads_;
        if (want != reads_)
        {
            reads_ = want;
            if (active() && ! fresh_)
            {
                settle(0, last_[0]);
                settle(1, last_[1]);
            }
        }
    }
    // The frame's reads in time order, `l` and `r` the first, as read: what the frame plays.
    void next(float& l, float& r, const float* moreL, const float* moreR) noexcept
    {
        if (fresh_) // from its steady state on this frame: no thump as it comes in
        {
            settle(0, l);
            settle(1, r);
            fresh_ = false;
        }
        const float fl = run(0, l), fr = run(1, r);
        for (int k = 0; k < reads_ - 1; ++k)
        {
            (void)run(0, moreL[k]);
            (void)run(1, moreR[k]);
        }
        last_[0] = fl;
        last_[1] = fr;
        fade_ = on_ ? std::min(1.0f, fade_ + 1.0f / kFadeFrames) : std::max(0.0f, fade_ - 1.0f / kFadeFrames);
        l += (fl - l) * fade_;
        r += (fr - r) * fade_;
    }
    static constexpr float kOn = 1.1f, kOff = 1.08f;
    static constexpr int kFadeFrames = 256;

private:
    struct Stage
    {
        float b0, a1, a2;
    };
    // Butterworth, two biquads, cutoff 0.21 of the doubled rate and 0.105 of the quadrupled
    static constexpr Stage kStages[2][2]{
        {{0.19825012f, -0.26248974f, 0.05549020f}, {0.27406859f, -0.36287592f, 0.45915030f}},
        {{0.06698952f, -1.00897540f, 0.27693349f}, {0.08498850f, -1.28007033f, 0.62002431f}}};
    const Stage* stages() const noexcept { return kStages[reads_ == 4 ? 1 : 0]; }
    float run(int c, float x) noexcept
    {
        for (int k = 0; k < 2; ++k)
        {
            const auto& g = stages()[k];
            float* s = s_[c][k];
            const float y = g.b0 * x + s[0];
            s[0] = 2 * g.b0 * x - g.a1 * y + s[1];
            s[1] = g.b0 * x - g.a2 * y;
            x = y;
        }
        return x;
    }
    void settle(int c, float x) noexcept
    {
        for (int k = 0; k < 2; ++k)
        {
            const auto& g = stages()[k];
            s_[c][k][1] = (g.b0 - g.a2) * x;
            s_[c][k][0] = (2 * g.b0 - g.a1) * x + s_[c][k][1];
        }
    }
    bool on_ = false, fresh_ = false;
    int reads_ = 2;
    float fade_ = 0;
    float last_[2]{};
    float s_[2][2][2]{};
};

class GrainPitch
{
public:
    void reset() noexcept
    {
        phase_ = 0;
        ratio_ = 1;
        head_[0] = head_[1] = 0;
        anchored_ = false;
        alias_.reset();
    }
    // Heard nowhere for `frames`: the pitch is at its target at once, nothing of the sound from before is left in its
    // filter, its phase moves on as it would have, and the grains start again where it plays once it is heard.
    void settle(float target, int frames) noexcept
    {
        ratio_ = target;
        alias_.reset();
        phase_ = (phase_ + frames) % kGrainFrames;
        anchored_ = false;
    }
    // After a jump the take reads elsewhere: the grains go on from its new place `at`, as if they had started there.
    void rebase(double at, float loop, float speed = 1) noexcept
    {
        anchored_ = true;
        const int phaseB = phase_ < kHalf ? phase_ + kHalf : phase_ - kHalf;
        const double ahead = static_cast<double>(speed) * static_cast<double>(ratio_ - 1);
        head_[0] = wrapAround(at + phase_ * ahead, static_cast<double>(loop));
        head_[1] = wrapAround(at + phaseB * ahead, static_cast<double>(loop));
    }
    // A slice starts, `lead` frames before its hit at `hit`: one grain at its full height plays it from there, so the
    // hit is whole and on time at any pitch. Just past its height, so the other grain is not put in place anew.
    void restart(double hit, double lead, float loop) noexcept
    {
        anchored_ = true;
        phase_ = kHalf + 1;
        head_[0] = head_[1] = wrapAround(hit - lead * static_cast<double>(ratio_), static_cast<double>(loop));
    }
    // One frame: the take plays the place `at` of its round now (in [0, round.loop)), moving `speed` frames a frame
    // (the tempo's varispeed). `target` is the pitch's ratio, on top of the speed. Each grain's read head moves on by
    // the step of each frame, so a change of speed bends it and never jumps it. The grains read inside the round.
    void next(const TakeLoop& round, double at, float target, float& l, float& r, float speed = 1) noexcept
    {
        place(at, round.loop, speed);
        easeToward(ratio_, target, kSmooth);
        const float step = ratio_ * speed;
        alias_.engage(step);
        read(round, at, speed, step, 0, l, r);
        if (alias_.active())
        {
            const int n = alias_.reads();
            float ml[3]{}, mr[3]{};
            for (int k = 1; k < n; ++k)
                read(round, at, speed, step, static_cast<float>(k) / static_cast<float>(n), ml[k - 1], mr[k - 1]);
            alias_.next(l, r, ml, mr);
        }
        move(step, round.loop);
    }
    float ratio() const noexcept { return ratio_; }
    // At `target` and `speed` it plays the take as it is, with no grains and no anti-aliasing: it may be read straight.
    bool plain(float target, float speed) const noexcept
    {
        return ratio_ == 1.0f && target == 1.0f && ! alias_.active() && speed <= AntiAlias::kOn;
    }
    // A frame read straight, when plain: the grains and the anti-aliasing move on as next() would move them, so a
    // shift that starts later finds them where they would be.
    void follow(double at, float loop, float speed) noexcept
    {
        place(at, loop, speed);
        alias_.engage(speed);
        move(speed, loop);
    }
    // What plays at `at` with no shift: the one read of the unshifted sound, so it is the same on every path
    static void unshifted(const TakeLoop& round, double at, float& l, float& r) noexcept
    {
        round.read(static_cast<float>(wrapAround(at, static_cast<double>(round.loop))), l, r);
    }

private:
    static constexpr int kHalf = kGrainFrames / 2;
    static constexpr float kSmooth = 0.002f; // about 10 ms
    // The grains' phases run all the time, so a shift starts from grains already in place. Each grain starts where it
    // plays. Unanchored, they are put in place at the ratio they ran at, before it moves.
    void place(double at, float loop, float speed) noexcept
    {
        if (! anchored_)
            rebase(at, loop, speed);
        if (phase_ == 0)
            head_[0] = at;
        if (phase_ == kHalf)
            head_[1] = at;
    }
    void move(float step, float loop) noexcept
    {
        for (double& h : head_)
            h = wrapAround(h + static_cast<double>(step), static_cast<double>(loop));
        if (++phase_ == kGrainFrames)
            phase_ = 0;
    }
    // What it plays `part` of a frame on
    void read(const TakeLoop& round, double at, float speed, float step, float part, float& l, float& r) const noexcept
    {
        if (ratio_ == 1.0f)
        {
            unshifted(round, at + static_cast<double>(part * speed), l, r);
            return;
        }
        float la, ra, lb, rb;
        const auto by = static_cast<double>(part * step);
        const auto loop = static_cast<double>(round.loop);
        round.read(static_cast<float>(wrapAround(head_[0] + by, loop)), la, ra);
        round.read(static_cast<float>(wrapAround(head_[1] + by, loop)), lb, rb);
        const float wa = 1.0f - std::fabs(static_cast<float>(phase_) - kHalf) / kHalf; // 0 at its ends, 1 halfway
        l = la * wa + lb * (1 - wa);
        r = ra * wa + rb * (1 - wa);
    }
    int phase_ = 0;
    float ratio_ = 1;
    double head_[2]{};
    bool anchored_ = false;
    AntiAlias alias_;
};

class DjFilter
{
public:
    void reset() noexcept
    {
        value_ = 0;
        mix_ = 0;
        s_[0] = s_[1] = s_[2] = s_[3] = 0;
        count_ = 0;
        madeFor_ = madeAt_ = -1;
    }
    // Heard nowhere: at the knob's place at once, with nothing of the sound from before left in it.
    void settle(int step) noexcept
    {
        value_ = static_cast<float>(step) / kFilterSteps;
        mix_ = std::min(1.0f, std::fabs(value_) * kFilterSteps);
        s_[0] = s_[1] = s_[2] = s_[3] = 0;
        count_ = 0;
        madeFor_ = madeAt_ = -1;
    }
    // At the centre and staying there: it leaves the take as it is.
    bool centred(int step) const noexcept { return step == 0 && value_ == 0; }
    // One frame, in place. `step` is the knob: -kFilterSteps to kFilterSteps.
    void next(int step, float rate, float& l, float& r) noexcept
    {
        const float target = static_cast<float>(step) / kFilterSteps;
        easeToward(value_, target, kSmooth);
        // The filtered sound comes in over the first step from the centre, so the centre itself is the take as it is
        const float wantMix = std::min(1.0f, std::fabs(value_) * kFilterSteps);
        mix_ = wantMix;
        if (mix_ == 0)
        {
            s_[0] = s_[1] = s_[2] = s_[3] = 0;
            return;
        }
        if ((value_ > 0) != high_) // across the centre: LP and HP swap at once, where the mix is nearly dry
            count_ = 0;
        if (count_ > 0)
            --count_;
        else if (value_ != madeFor_ || rate != madeAt_) // the coefficients every 16 frames, if it moved
        {
            count_ = 15;
            madeFor_ = value_;
            madeAt_ = rate;
            const float fc = value_ < 0 ? 20000.0f * std::pow(60.0f / 20000.0f, -value_)
                                        : 20.0f * std::pow(10000.0f / 20.0f, value_);
            const float g = std::tan(3.14159265f * std::min(fc, 0.45f * rate) / rate);
            constexpr float k = 1.0f / 0.8f; // Q 0.8: a slight lift at the cutoff, as DJ filters have
            a1_ = 1.0f / (1.0f + g * (g + k));
            a2_ = g * a1_;
            a3_ = g * a2_;
            k_ = k;
            high_ = value_ > 0;
        }
        l = l * (1 - mix_) + band(l, s_[0], s_[1]) * mix_;
        r = r * (1 - mix_) + band(r, s_[2], s_[3]) * mix_;
    }

private:
    static constexpr float kSmooth = 0.002f;
    float band(float v0, float& ic1, float& ic2) const noexcept
    {
        const float v3 = v0 - ic2;
        const float v1 = a1_ * ic1 + a2_ * v3;
        const float v2 = ic2 + a2_ * ic1 + a3_ * v3;
        ic1 = 2 * v1 - ic1;
        ic2 = 2 * v2 - ic2;
        return high_ ? v0 - k_ * v1 - v2 : v2;
    }
    float value_ = 0, mix_ = 0;
    float a1_ = 1, a2_ = 0, a3_ = 0, k_ = 1;
    bool high_ = false;
    float s_[4]{};
    int count_ = 0;
    float madeFor_ = -1, madeAt_ = -1; // the place and rate the coefficients were made for
};

// SLICE's place in a take: where it reads now, and the read before it. Each new start is a crossfade of kSliceFade
// frames that ends on the slice's top, so its hit is whole.
inline constexpr int kSliceFade = 64; // from one slice to the next, about 1.5 ms
inline constexpr int kSliceOut = 512; // from a slice to silence, about 12 ms: a held note cut faster clicks
struct SlicePlace
{
    double start = 0, length = 0; // the slice in the round, or a part of it in a stutter, as the clock counts it
    double until = 0;             // how far into it the step it was cut for reaches (base::SliceCut)
    double top = 0, hit = 0;      // the audio it plays, and where in it it starts: its end when it plays backward
    int dir = 1;                  // the way it plays, -1 backward
    bool changed = false;         // the groove changes it
    bool waits = false;           // the groove was just put on: it starts with the next slice
    int number = -1;              // the step of the round, and what the groove made of it as it started
    SliceStep step{};
    double into = 0;     // how far the clock is in it, from the start of its crossfade
    double last = 0;     // the clock's place then
    double at = 0;       // where it reads, in the round before POSITION
    int way = 1;         // the way it reads now: against `dir` in a PING-PONG gap
    bool silent = false; // in a SILENCE gap, or left out by the groove
    double oldAt = 0;
    int oldWay = 1, fadeLeft = 0, fadeFrames = kSliceFade;
    bool mutedNext = false; // the groove leaves the next slice out
    bool oldSilent = false;
    GrainPitch oldPitch;
};

// How a take's clock becomes what it plays. The clock's place `p` runs around the round at `rate` frames a frame, and
// POSITION moves the audio under it. REPITCH reads at that place, like a record. SLICE starts a slice as the clock
// passes each marker and reads it at the take's own speed. One that ends before the next marker goes on as SLICE GAP
// says. A groove changes what each of its steps reads (base::SliceGrid). On REPITCH they read at the clock's speed, so
// they have no gaps.
// The pitch's grains read at either place.
struct TakeReader
{
    TakeLoop round;
    double loop = 0;  // the round's frames as the clock counts them
    double moved = 0; // POSITION, around the round
    double rate = 1;  // the clock's frames a frame
    double slice = 0; // the frames between its markers, as the clock counts them. 0: REPITCH with no groove
    SliceGap gap = SliceGap::Loop;
    SlicePlace* sliced = nullptr; // the take's own, carried from one period to the next
    double own = 1;               // the frames a slice reads a frame: 1 on SLICE, the clock's on REPITCH
    int perBeat = 1;              // steps in a beat
    Groove groove{};
    double stepFrames = 0; // from one of the groove's steps to the next, 0 as `slice`

    void read(GrainPitch& pitch, double p, float ratio, float& l, float& r) const noexcept
    {
        if (slice <= 0)
        {
            pitch.next(round, place(p), ratio, l, r, speed());
            return;
        }
        SlicePlace& s = *sliced;
        pitch.next(round, place(s.at), ratio, l, r, way(s.way));
        if (s.fadeLeft == 0)
        {
            fade(s, 0, 0, l, r);
            return;
        }
        float lo, ro;
        s.oldPitch.next(round, place(s.oldAt), ratio, lo, ro, way(s.oldWay));
        fade(s, lo, ro, l, r);
    }
    // When the pitch is plain: read straight, its grains kept moving
    void readPlain(GrainPitch& pitch, double p, float& l, float& r) const noexcept
    {
        if (slice <= 0)
        {
            const double at = place(p);
            GrainPitch::unshifted(round, at, l, r);
            pitch.follow(at, round.loop, speed());
            return;
        }
        const SlicePlace& s = *sliced;
        const double at = place(s.at);
        GrainPitch::unshifted(round, at, l, r);
        pitch.follow(at, round.loop, way(s.way));
        float lo = 0, ro = 0;
        if (s.fadeLeft > 0)
            GrainPitch::unshifted(round, place(s.oldAt), lo, ro);
        fade(s, lo, ro, l, r);
    }
    // A jump to the place `p`: the grains go on from there, SLICE where it would be had it played from its marker
    void rebase(GrainPitch& pitch, double p) const noexcept
    {
        if (slice <= 0)
        {
            pitch.rebase(place(p), round.loop, speed());
            return;
        }
        enter(p);
        sliced->fadeLeft = 0;
        pitch.rebase(place(sliced->at), round.loop, way(sliced->way));
    }
    bool plain(const GrainPitch& pitch, float ratio) const noexcept
    {
        return pitch.plain(ratio, slice <= 0 ? speed() : static_cast<float>(own));
    }
    // The place one frame on
    void step(GrainPitch& pitch, double& p) const noexcept
    {
        p = wrapAround(p + rate, loop);
        if (slice > 0)
            stepSlice(pitch, p);
    }

private:
    float speed() const noexcept { return static_cast<float>(rate); }
    float way(int w) const noexcept { return static_cast<float>(w * own); }
    // Where it reads for the place `p` of the round, around the round
    double place(double p) const noexcept { return wrapAround(p - moved, loop); }
    static void fade(const SlicePlace& s, float lo, float ro, float& l, float& r) noexcept
    {
        float old = static_cast<float>(s.fadeLeft) / static_cast<float>(s.fadeFrames);
        if (s.silent) // a rounder curve, with nothing coming in to cover it
            old *= old * (3 - 2 * old);
        const float a = s.silent ? 0.0f : 1 - old, b = s.oldSilent ? 0.0f : old;
        l = l * a + lo * b;
        r = r * a + ro * b;
    }
    // Places in the round, the short way around it
    double shortWay(double x) const noexcept { return x > loop / 2 ? x - loop : x < -loop / 2 ? x + loop : x; }
    base::SliceGrid<double> grid() const noexcept { return {slice, stepFrames > 0 ? stepFrames : slice, loop, 0.5}; }
    static base::StepPlay playOf(const SliceStep& s, int number) noexcept
    {
        return {s.from, s.parts, s.back, s != SliceStep{number}};
    }
    // Whether the groove leaves out what comes after its slice
    bool mutesNext(const SlicePlace& s) const noexcept
    {
        const auto g = grid();
        return groove.on() && s.start + s.until > g.stepEnd(s.number) - 1 &&
               sliceStep(groove, (s.number + 1) % g.steps(), g.steps(), perBeat).silent;
    }
    // At the end of its step, in the middle of its slice: whether the slice goes on, as the groove leaves the next step
    // alone too
    bool goesOn(SlicePlace& s) const noexcept
    {
        const auto g = grid();
        const int next = s.number + 1;
        if (s.mutedNext || (groove.on() && sliceStep(groove, next, g.steps(), perBeat) != SliceStep{next}))
            return false;
        s.number = next;
        s.step = {next};
        s.until = g.cut(g.stepTop(next), next, {}).until;
        s.mutedNext = mutesNext(s);
        return true;
    }
    // The slice whose crossfade has started at the place `p`, read at its own speed so its top is on its marker, and
    // where it is by then, its gap's turns included. `on`: the clock went on to it, it did not jump there
    void enter(double p, bool on = false) const noexcept
    {
        SlicePlace& s = *sliced;
        const auto g = grid();
        const double least = std::min({g.slice, g.step, loop}), lead = kSliceFade * rate;
        double ahead = p + lead;
        if (ahead >= loop)
            ahead -= loop;
        if (loop - std::floor((ahead + g.close) / least) * least < 1) // the round's end, by a rounding: its top
            ahead -= loop;
        const int number = g.stepAt(ahead);
        SliceStep now{number};
        if (on && number == s.number && // in its roll: another groove starts with the next step
            g.cut(ahead, number, playOf(s.step, number)).start > g.stepTop(number) + g.close)
            now = s.step;
        else if (groove.on() && ! s.waits)
            now = sliceStep(groove, number, g.steps(), perBeat);
        const auto play = playOf(now, number);
        const auto cut = g.cut(ahead, number, play);
        s.number = number;
        s.step = now;
        s.changed = play.changed;
        s.start = cut.start;
        s.length = cut.length;
        s.until = cut.until;
        s.into = ahead - s.start;
        s.last = p;
        s.mutedNext = mutesNext(s);
        s.top = cut.top;
        s.dir = s.way = now.back ? -1 : 1;
        // Backward it ends on its hit, so on a faster master it starts nearer to it. Its crossfade starts at its end,
        // so the hit of the slice after it stays out
        s.hit = now.back ? s.top + std::min(s.length - kSliceFade * own, s.length / rate * own) : s.top;
        toHit(s);
        s.silent = now.silent;
        if (s.silent)
            return;
        const double into = s.into;
        double played = into / rate;
        while (played >= toTurn(s)) // each turn is nearly a slice's length on, or it ends here
        {
            const double next = toTurn(s);
            s.at += s.way * own * next;
            played -= next;
            s.into = into - played * rate;
            if (! turns(s))
                break;
            turn(s);
            if (s.silent)
                break;
        }
        s.at += s.way * own * played;
        s.into = into;
    }
    // How long a slice fades into a SILENCE gap: no longer than the gap, so a small change of tempo is not heard as a
    // dip
    double fadeOut(const SlicePlace& s) const noexcept
    {
        const double plays = s.length / own, gone = s.length / rate - plays;
        return std::max<double>(std::floor(std::min({gone, plays / 4, static_cast<double>(kSliceOut)})), kSliceFade);
    }
    // The frames until it reaches its slice's end, a fade early so the next slice's hit stays out, or going back, its
    // top
    double toTurn(const SlicePlace& s) const noexcept
    {
        const double early = gap == SliceGap::Silence ? fadeOut(s) : s.way < 0 ? 0 : kSliceFade;
        return (s.way < 0 ? s.at - s.top : s.top + s.length - s.at) / own - early;
    }
    // Whether it turns there. A gap no longer than the fade is played through, so at its own tempo a take sounds as it
    // is. So is one its step ends in the fade of.
    bool turns(const SlicePlace& s) const noexcept
    {
        if (s.until < s.length && (s.until - s.into) / rate <= fadeOut(s))
            return false;
        return s.way != s.dir || (s.length >= 4 * kSliceFade && (s.length - s.into) / rate > kSliceFade);
    }
    // What SLICE GAP does there
    void turn(SlicePlace& s) const noexcept
    {
        if (gap == SliceGap::PingPong)
            s.way = -s.way;
        else if (gap == SliceGap::Silence)
            s.silent = true;
        else
            toHit(s);
    }
    // Reads from a fade before its hit
    void toHit(SlicePlace& s) const noexcept { s.at = s.hit - s.dir * own * kSliceFade; }
    // The grains from where it is, its slice's hit on time
    void restart(const SlicePlace& s, GrainPitch& pitch) const noexcept
    {
        const double lead = s.dir < 0 ? std::min(s.hit - s.at, 0.0) : std::max(s.hit - s.at, 0.0);
        pitch.restart(place(s.at + lead), lead, round.loop);
    }
    // What plays goes on, fading out
    static void leave(SlicePlace& s, const GrainPitch& pitch, int frames = kSliceFade) noexcept
    {
        s.oldAt = s.at;
        s.oldWay = s.way;
        s.oldSilent = s.silent;
        s.oldPitch = pitch;
        s.fadeLeft = s.fadeFrames = frames;
    }
    void stepSlice(GrainPitch& pitch, double p) const noexcept
    {
        SlicePlace& s = *sliced;
        s.at += s.way * own;
        if (s.fadeLeft > 0)
        {
            s.oldAt += s.oldWay * own;
            --s.fadeLeft;
        }
        s.into += shortWay(p - s.last);
        s.last = p;
        if (s.into < -1 || s.into >= s.length || (s.into >= s.until && ! goesOn(s)))
        {
            leave(s, pitch);
            s.waits = false;
            enter(p, true);
            restart(s, pitch);
            return;
        }
        if (s.silent)
            return;
        const double left = (s.until - s.into) / rate;
        if (s.mutedNext && s.fadeLeft == 0 && left <= std::min<double>(kSliceOut, s.length / rate / 4))
        {
            leave(s, pitch, std::max(static_cast<int>(left), 1));
            s.silent = true;
            return;
        }
        if (toTurn(s) > 0 || ! turns(s))
            return;
        if (gap != SliceGap::PingPong) // a cut, not a turn on the spot
            leave(s, pitch, gap == SliceGap::Silence ? static_cast<int>(fadeOut(s)) : kSliceFade);
        turn(s);
        if (gap == SliceGap::Loop)
            restart(s, pitch);
    }
};
} // namespace engine
