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

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace engine
{
// What the knobs set, as stored with the take.
struct TakeControls
{
    static constexpr int kLevelOff = -400; // the lowest LEVEL step: silent
    int level10 = 0;        // LEVEL in tenths of a dB, kLevelOff to +60
    int cents = 0;          // PITCH in cents
    int filter = 0;         // -20 (low-pass, closed) to +20 (high-pass, closed), 0 flat
    int start16 = 0;        // where its loop starts in the take, in sixteenths of a beat: a multiple of its LENGTH
    int lengthQuarters = 0; // its loop in quarter beats, 1 up to its beats x 4. 0: all of it
    int position = 0;       // POSITION: its audio moved inside its loop, in frames, later when positive
    bool operator== (const TakeControls&) const = default;
};

inline constexpr int kFilterSteps = 20;
inline constexpr int kPositionMax = 22050; // POSITION's reach either way, in frames: half a second at 44.1 kHz

// The knobs of performing mode on the selected take: 1 LEVEL, 2 PITCH, 3 FILTER, 4 START, 5 LENGTH, 6 POSITION.
// `reset` (a tap on its label) puts the knob's control back. START picks a slice of the take as long as its LENGTH, and
// wraps around the take. LENGTH halves and doubles, from a quarter beat up to the beats the take recorded, never past
// them, and takes START down to a slice of its new length. POSITION moves by frames, `steps` already sped up by a fast
// turn.
inline TakeControls adjustControl(TakeControls c, int knob, int steps, bool reset, bool fine, int beats,
                                  int pitchRange) noexcept
{
    const int sixteenths = std::max(beats * 16, 1), quarters = std::max(beats * 4, 1);
    switch (knob)
    {
    case 1: c.level10 = reset ? 0 : std::clamp(c.level10 + steps * (fine ? 1 : 10), TakeControls::kLevelOff, 60); break;
    case 2: c.cents = reset ? 0 : std::clamp(c.cents + steps * (fine ? 1 : 100), -pitchRange * 100, pitchRange * 100); break;
    case 3: c.filter = reset ? 0 : std::clamp(c.filter + steps, -kFilterSteps, kFilterSteps); break;
    case 4:
    {
        const int slice = (c.lengthQuarters <= 0 ? quarters : c.lengthQuarters) * 4;
        const int slices = std::max(sixteenths / slice, 1);
        c.start16 = reset ? 0 : ((c.start16 / slice + steps) % slices + slices) % slices * slice;
        break;
    }
    case 5:
    {
        int q = c.lengthQuarters <= 0 ? quarters : c.lengthQuarters;
        for (int i = 0; ! reset && i < std::abs(steps); ++i)
            if (steps > 0 && q * 2 <= quarters)
                q *= 2;
            else if (steps < 0 && q % 2 == 0)
                q /= 2;
        c.lengthQuarters = reset || q >= quarters ? 0 : q;
        const int slice = (c.lengthQuarters <= 0 ? quarters : c.lengthQuarters) * 4;
        c.start16 = c.start16 / slice * slice;
        if (c.start16 + slice > sixteenths) // a slice that would run past the take's end
            c.start16 = 0;
        break;
    }
    case 6: c.position = reset ? 0 : std::clamp(c.position + steps, -kPositionMax, kPositionMax); break;
    default: break;
    }
    return c;
}
// A turn. `fine` (SHIFT) steps LEVEL by a tenth of a dB and PITCH by a cent. The other knobs have no finer step.
inline TakeControls stepControl(const TakeControls& c, int knob, int steps, bool fine, int beats, int pitchRange) noexcept
{
    return adjustControl(c, knob, steps, false, fine, beats, pitchRange);
}
// A tap on the knob's label: back to where a take starts
inline TakeControls resetControl(const TakeControls& c, int knob, int beats) noexcept
{
    return adjustControl(c, knob, 0, true, false, beats, 0);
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
inline KeptControls keepControls(const TakeControls& set, int setBeats, const TakeControls& wanted, int nowBeats) noexcept
{
    const TakeControls shown = rescaleControls(set, setBeats, nowBeats);
    if (setBeats <= 0 || wanted.start16 != shown.start16 || wanted.lengthQuarters != shown.lengthQuarters)
        return {wanted, nowBeats};
    TakeControls c = wanted;
    c.start16 = set.start16;
    c.lengthQuarters = set.lengthQuarters;
    return {c, setBeats};
}
inline constexpr int kGrainFrames = 2048; // 46 ms at 44.1 kHz

// LEVEL's gain, from tenths of a dB
inline float levelGain(int tenths) noexcept
{
    return tenths <= TakeControls::kLevelOff ? 0.0f : std::pow(10.0f, static_cast<float>(tenths) / 200.0f);
}
inline float pitchRatio(float semitones) noexcept { return std::exp2(semitones / 12.0f); }

// The take's frames, stereo interleaved, one round of `frames` that loops on itself.
struct TakeAudio
{
    const float* buffer = nullptr;
    std::uint32_t frames = 0;

    // Linear between frames, `pos` already in [0, frames).
    void read(float pos, float& l, float& r) const noexcept
    {
        const auto i0 = static_cast<std::uint32_t>(pos);
        const float frac = pos - static_cast<float>(i0);
        const std::uint32_t i1 = i0 + 1 >= frames ? 0 : i0 + 1;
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
        while (pos >= n)
            pos -= n;
        return pos;
    }
};

// A take read faster than it was cut would fold its highs back into the band. Read that fast, the voice reads two
// times a frame, or four above twice the speed, evenly through the frame's step, through a fourth-order low-pass at 0.42
// of the output's rate, and keeps the first. It fades in and out over kFadeFrames, so it never cuts to the dry read.
// Faster than four times, the highs still fold.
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
    // `step`: the take's frames a frame. On above kOn, off below kOff, so a rate near the line does not flap. Above
    // twice the speed it reads four times a frame, from its last output, so the change does not step.
    void engage(float step) noexcept
    {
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
            (void) run(0, moreL[k]);
            (void) run(1, moreR[k]);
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
    static constexpr Stage kStages[2][2] {{{0.19825012f, -0.26248974f, 0.05549020f}, {0.27406859f, -0.36287592f, 0.45915030f}},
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
    float last_[2] {};
    float s_[2][2][2] {};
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
    // After a jump the take reads elsewhere: the grains go on from its new place `at`, as if they had started there.
    void rebase(double at, float loop, float speed = 1) noexcept
    {
        anchored_ = true;
        const int phaseB = phase_ < kHalf ? phase_ + kHalf : phase_ - kHalf;
        const double ahead = static_cast<double>(speed) * static_cast<double>(ratio_ - 1);
        head_[0] = wrap(at + phase_ * ahead, loop);
        head_[1] = wrap(at + phaseB * ahead, loop);
    }
    // One frame: the take plays the place `at` of its round now (in [0, round.loop)), moving `speed` frames a frame
    // (the tempo's varispeed). `target` is the pitch's ratio, on top of the speed. Each grain's read head moves on by
    // the step of each frame, so a change of speed bends it and never jumps it. The grains read inside the round.
    void next(const TakeLoop& round, double at, float target, float& l, float& r, float speed = 1) noexcept
    {
        ratio_ += (target - ratio_) * kSmooth;
        if (std::fabs(ratio_ - target) < 1e-5f)
            ratio_ = target;
        // The grains' phases run all the time, so a shift starts from grains already in place. Both start where it plays.
        if (! anchored_)
            rebase(at, round.loop, speed);
        if (phase_ == 0)
            head_[0] = at;
        if (phase_ == kHalf)
            head_[1] = at;
        const float step = ratio_ * speed;
        alias_.engage(step);
        read(round, at, speed, step, 0, l, r);
        if (alias_.active())
        {
            const int n = alias_.reads();
            float ml[3], mr[3];
            for (int k = 1; k < n; ++k)
                read(round, at, speed, step, static_cast<float>(k) / static_cast<float>(n), ml[k - 1], mr[k - 1]);
            alias_.next(l, r, ml, mr);
        }
        for (double& h : head_)
            h = wrap(h + static_cast<double>(step), round.loop);
        if (++phase_ == kGrainFrames)
            phase_ = 0;
    }
    float ratio() const noexcept { return ratio_; }

private:
    static constexpr int kHalf = kGrainFrames / 2;
    static constexpr float kSmooth = 0.002f; // about 10 ms
    // What it plays `part` of a frame on
    void read(const TakeLoop& round, double at, float speed, float step, float part, float& l, float& r) const noexcept
    {
        if (ratio_ == 1.0f)
        {
            round.read(static_cast<float>(wrap(at + static_cast<double>(part * speed), round.loop)), l, r);
            return;
        }
        float la, ra, lb, rb;
        const auto by = static_cast<double>(part * step);
        round.read(static_cast<float>(wrap(head_[0] + by, round.loop)), la, ra);
        round.read(static_cast<float>(wrap(head_[1] + by, round.loop)), lb, rb);
        const float wa = 1.0f - std::fabs(static_cast<float>(phase_) - kHalf) / kHalf; // 0 at its ends, 1 halfway
        l = la * wa + lb * (1 - wa);
        r = ra * wa + rb * (1 - wa);
    }
    static double wrap(double pos, float frames) noexcept
    {
        const auto n = static_cast<double>(frames);
        while (pos >= n)
            pos -= n;
        while (pos < 0)
            pos += n;
        return pos;
    }
    int phase_ = 0;
    float ratio_ = 1;
    double head_[2] {};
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
    }
    // One frame, in place. `step` is the knob: -kFilterSteps to kFilterSteps.
    void next(int step, float rate, float& l, float& r) noexcept
    {
        const float target = static_cast<float>(step) / kFilterSteps;
        value_ += (target - value_) * kSmooth;
        if (std::fabs(value_ - target) < 1e-5f)
            value_ = target;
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
        if (count_-- <= 0) // the coefficients every 16 frames
        {
            count_ = 15;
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
    float s_[4] {};
    int count_ = 0;
};
} // namespace engine
