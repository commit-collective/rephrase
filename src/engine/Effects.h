// The effects: what they are, what their knobs set, and one place that runs any of them (FxUnit). MAIN has one unit
// and each take a chain of three (FxChain). The table fxDef() is the one list of the effects. The app's knobs, the
// screen and the session file read it.
//
// A unit works in place. Its effect changes with a short fade, its knobs glide, and it stops working while it is
// silent. Its delay memory comes from outside (kFxLineFloats of it) and is never cleared: what was written before the
// effect began counts as silence. Times in beats follow the clock the caller passes, the master's.
//
// Plain real-time code: no allocation, no locks (tests/effects_test.cpp).
#pragma once

#include "engine/FxShapes.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <variant>

namespace engine
{
enum class FxType : std::uint8_t
{
    None,
    Echo,
    Reverb,
    Repeat,
    Ducker,
    Chorus,
    Flanger,
    Phaser,
    Drive,
    LoFi,
    Eq,
    Compressor,
    Wash,
    Count
};

inline constexpr int kFxKnobs = 5; // an effect's own knobs, at most four, then its amount
inline constexpr int kFxAmount = kFxKnobs - 1;
inline constexpr int kChainSlots = 3;

// What a knob sets: a number of `unit`, or one of the names in `list`. One without a name is not used.
struct FxParam
{
    const char* name = "";
    const char* unit = "";
    int min = 0, max = 0, def = 0;
    const char* const* list = nullptr;
};
struct FxDef
{
    const char* name = ""; // on the screen
    const char* key = "";  // in a session file, never changed once released
    bool onMain = false, onTake = false;
    std::array<FxParam, kFxKnobs> params{};
};
const FxDef& fxDef(FxType type) noexcept;

// One effect and its knobs
struct FxSlot
{
    FxType type = FxType::None;
    std::array<std::int16_t, kFxKnobs> value{};
    bool operator==(const FxSlot&) const = default;
};
using FxSlots = std::array<FxSlot, kChainSlots>;
FxSlot freshFx(FxType type) noexcept;      // with its knobs at rest
FxSlot fittedFx(const FxSlot& s) noexcept; // kept to its knobs' ranges
// What the names on a fitted effect's knobs stand for: the beats of its TIME, SIZE or RATE, 0 when it has none, and a
// compressor's ratio
double fxBeats(const FxSlot& s) noexcept;
float fxRatio(const FxSlot& s) noexcept;

// The master's beats: the place in its bar of a period's first frame, in beats from the bar, and the beats in a frame
struct FxClock
{
    double beat = 0;
    double perFrame = 120.0 / 60.0 / 44100.0;
};

// The delay memory of one unit: stereo frames, a power of two. One beat at 41 BPM and above fits.
inline constexpr std::uint32_t kFxLineFrames = 65536;
inline constexpr std::size_t kFxLineFloats = std::size_t{2} * kFxLineFrames;

class FxLine
{
public:
    void attach(float* floats) noexcept { data_ = floats; }
    bool attached() const noexcept { return data_ != nullptr; }
    void forget() noexcept { written_ = 0; }
    std::uint32_t written() const noexcept { return written_; }
    void push(float l, float r) noexcept
    {
        data_[2 * pos_] = l;
        data_[2 * pos_ + 1] = r;
        pos_ = (pos_ + 1) & (kFxLineFrames - 1);
        written_ += written_ < kFxLineFrames ? 1 : 0;
    }
    // The frame pushed `ago` pushes back, 1 for the last. Silence before the first.
    void at(std::uint32_t ago, float& l, float& r) const noexcept
    {
        if (ago > written_)
        {
            l = r = 0;
            return;
        }
        const std::uint32_t k = (pos_ - ago) & (kFxLineFrames - 1);
        l = data_[2 * k];
        r = data_[2 * k + 1];
    }
    // Between two frames, `ago` at least 1
    void between(float ago, float& l, float& r) const noexcept
    {
        const auto whole = static_cast<std::uint32_t>(ago);
        const float part = ago - static_cast<float>(whole);
        float l1, r1;
        at(whole, l, r);
        at(whole + 1, l1, r1);
        l += part * (l1 - l);
        r += part * (r1 - r);
    }
    float* data() noexcept { return data_; } // for an effect that lays it out itself

private:
    float* data_ = nullptr;
    std::uint32_t pos_ = 0, written_ = 0;
};

// A value that glides to where its knob is, a share of the way each block, straight inside it. The first is at once.
class FxGlide
{
public:
    void to(float target, int frames, float share = 0.15f) noexcept
    {
        if (! begun_)
        {
            begun_ = true;
            now_ = target;
        }
        const float d = target - now_;
        const bool there = d < 1e-5f && d > -1e-5f;
        step_ = (there ? d : d * share) / static_cast<float>(frames);
    }
    float next() noexcept { return now_ += step_; }
    void skip(int frames) noexcept { now_ += step_ * static_cast<float>(frames); }
    float now() const noexcept { return now_; }

private:
    float now_ = 0, step_ = 0;
    bool begun_ = false;
};

// A one-knob tone: -50 dark, 0 flat, +50 thin
class FxTone
{
public:
    void set(float tone, float rate, int frames) noexcept;
    void run(float& l, float& r) noexcept
    {
        const float a = low_.next(), b = high_.next();
        lowL_ += a * (l - lowL_);
        lowR_ += a * (r - lowR_);
        highL_ += b * (lowL_ - highL_);
        highR_ += b * (lowR_ - highR_);
        l = lowL_ - highL_;
        r = lowR_ - highR_;
    }

private:
    FxGlide low_, high_;
    float lowL_ = 0, lowR_ = 0, highL_ = 0, highR_ = 0;
};

// What an effect gets for a short block
struct FxBlock
{
    float *l = nullptr, *r = nullptr;
    int frames = 0;
    const FxSlot& slot;
    bool on = true;
    FxClock clock;
    float rate = 44100;
    FxLine& line;
    float knob(int k) const noexcept { return static_cast<float>(slot.value[static_cast<std::size_t>(k)]); }
    int pick(int k) const noexcept { return slot.value[static_cast<std::size_t>(k)]; }
    float share(int k) const noexcept { return knob(k) / 100.0f; }
};

namespace fx
{
struct None
{
    void run(const FxBlock&) noexcept {}
};
class Echo
{
public:
    void run(const FxBlock& b) noexcept;

private:
    FxGlide send_, dry_, wet_, back_, cross_;
    FxTone tone_;
    float ago_ = 0, oldAgo_ = 0; // the delay in frames, and the one it fades from
    int fade_ = 0;               // frames left of that
};
// The space of a reverb: four diffusers, then eight delays that feed each other. Its memory is the caller's. One of
// size 2 is a hall: its delays are twice as long and four of them drift, so a very long tail does not ring, and its
// first reflections fill the wait before them.
template <std::uint32_t kSize> class Tank
{
    static constexpr std::size_t kLines = 8;
    static constexpr std::uint32_t kDiffuse = 1024, kLong = 4096 * kSize;
    static constexpr std::array<std::uint32_t, 4> kDiffusers{142, 107, 379, 277};
    static constexpr std::array<std::uint32_t, kLines> kLongs{1123, 1361, 1597, 1867, 2137, 2467, 2797, 3181};

public:
    static constexpr std::size_t kFloats = kDiffusers.size() * kDiffuse + kLines * kLong;
    // How long it rings, and what stays each time round of what is above `dampHz`
    void set(float seconds, float dampHz, float keep, float rate) noexcept;
    void run(float* memory, float x, float& l, float& r) noexcept;

private:
    // Odd at any size, so no two share a beat
    static constexpr std::uint32_t longOf(std::size_t k) noexcept { return kLongs[k] * kSize + kSize - 1; }

    std::array<float, kLines> held_{}, back_{}; // back_: what each delay gives back for `seconds_`
    std::array<float, 2> drift_{1, 0};          // turns slowly
    float seconds_ = 0, damp_ = 1, keep_ = 0, turn_ = 0;
    std::uint32_t pos_ = 0, written_ = 0;
};
// Takes the lows out, 18 dB for each octave. `peak` is how much the place it starts from stands out: 1 is flat.
class HighPass
{
public:
    void set(float hz, float peak, float rate) noexcept;
    float run(float x, std::size_t side = 0) noexcept;

private:
    // What it holds of a side: its first pole, then the other two
    struct Held
    {
        float low = 0, s1 = 0, s2 = 0;
    };
    std::array<Held, 2> held_{};
    float low_ = 0, g_ = 0, k_ = 1, a_ = 1;
};
class Reverb
{
public:
    void run(const FxBlock& b) noexcept;

private:
    FxGlide send_, dry_, wet_, pre_, width_;
    FxTone tone_;
    HighPass cut_;
    Tank<1> tank_;
    std::uint32_t pos_ = 0, written_ = 0;
};
class Repeat
{
public:
    void run(const FxBlock& b) noexcept;

private:
    static void loop(const FxLine& line, std::uint32_t size, std::uint32_t played, float& l, float& r) noexcept;
    bool looping_ = false;
    std::uint32_t size_ = 0, oldSize_ = 0;     // the loop's frames, and the size it fades from
    std::uint32_t played_ = 0, oldPlayed_ = 0; // frames since it began, at each size's tempo
    int fade_ = 0, release_ = 0;
    int pick_ = 0; // SIZE as it loops
};
class Ducker
{
public:
    void run(const FxBlock& b) noexcept;

private:
    float gain_ = 1;
};
class Chorus
{
public:
    void run(const FxBlock& b) noexcept;

private:
    float phase_ = 0;
    FxGlide left_, right_;
};
class Flanger
{
public:
    void run(const FxBlock& b) noexcept;

private:
    float phase_ = 0;
    FxGlide ago_, back_;
};
class Phaser
{
public:
    void run(const FxBlock& b) noexcept;

private:
    static constexpr std::size_t kStages = 6;
    float phase_ = 0;
    FxGlide turn_, back_;
    std::array<std::array<float, kStages>, 2> held_{};
    std::array<float, 2> last_{};
};
class Drive
{
public:
    void run(const FxBlock& b) noexcept;

private:
    FxGlide in_, out_;
    FxTone tone_;
};
class LoFi
{
public:
    void run(const FxBlock& b) noexcept;

private:
    FxTone tone_;
    int held_ = 0;
    float l_ = 0, r_ = 0;
};
class Eq
{
public:
    void run(const FxBlock& b) noexcept;

private:
    struct Band
    {
        shape::Biquad filter;
        std::array<float, 2> s1{}, s2{};
        FxGlide db;
        float setDb = 0, setHz = 0;
        void shape(int kind, float hz, float rate) noexcept; // as shape::eqBand
        void run(float* x, int side, int frames) noexcept;
    };
    std::array<Band, 3> bands_{};
    FxGlide hz_;
};
class Compressor
{
public:
    void run(const FxBlock& b) noexcept;

private:
    float level_ = 0, gain_ = 1; // the detector, and the gain now
    bool begun_ = false;
};
// Everything washes away under one amount: a high-pass that climbs, then a hall that rings longer and longer. Off, or
// at 0, what comes in passes whole and the hall rings out.
class Wash
{
public:
    void run(const FxBlock& b) noexcept;

private:
    FxGlide send_, wet_, in_;
    HighPass cut_;
    float top_ = 0;
    Tank<2> tank_;
};
} // namespace fx

// One place for an effect
class FxUnit
{
public:
    void attach(float* lineFloats) noexcept { line_.attach(lineFloats); }
    // Off, an echo, a reverb or a wash rings out and the others fade away. A repeat keeps listening.
    void set(const FxSlot& slot, bool on = true) noexcept
    {
        if (wanted_ != slot)
            wanted_ = fittedFx(slot);
        on_ = on;
    }
    // Off with nothing left ringing, over about 4 ms: what comes next is heard whole
    void cut() noexcept
    {
        on_ = false;
        cut_ = true;
    }
    void process(float* l, float* r, int frames, const FxClock& clock, double rate) noexcept;
    // Nothing to do until it is set to another effect or something is played into it
    bool idle() const noexcept { return ! cut_ && wanted_.type == type() && (type() == FxType::None || asleep_); }
    // One with a tail that may still sound once nothing comes in
    bool rings() const noexcept { return ! asleep_ && hasTail(type()); }
    // Setting `slot` cuts short what still rings
    bool cuts(const FxSlot& slot) const noexcept { return rings() && slot.type != type(); }
    // `to`, which is idle, goes on as this one, with all it holds. This one starts afresh with the memory of `to`, and
    // with a sound that begins now.
    void handOver(FxUnit& to) noexcept;
    // Its sound was played without it: what comes next may be in the middle of one
    void passBy() noexcept { sounding_ = true; }

private:
    using Effect = std::variant<fx::None, fx::Echo, fx::Reverb, fx::Repeat, fx::Ducker, fx::Chorus, fx::Flanger,
                                fx::Phaser, fx::Drive, fx::LoFi, fx::Eq, fx::Compressor, fx::Wash>;
    static_assert(std::variant_size_v<Effect> == static_cast<std::size_t>(FxType::Count)); // in the enum's order
    FxType type() const noexcept { return static_cast<FxType>(effect_.index()); }
    // These mix themselves with what comes in, on or off
    static constexpr bool hasTail(FxType t) noexcept
    {
        return t == FxType::Echo || t == FxType::Reverb || t == FxType::Wash;
    }
    void start(FxType type) noexcept;

    Effect effect_;
    FxSlot wanted_, slot_; // what is asked for, and what runs: its last values while it fades out
    bool on_ = true, asleep_ = false;
    bool cut_ = false;        // it goes over to what comes in, then starts afresh
    bool sounding_ = true;    // the last frames in were not silent
    float blend_ = 0;         // how much of the effect replaces what came in
    std::uint32_t quiet_ = 0; // frames of silence so far
    std::uint32_t fed_ = 0;   // frames since it began, up to kWarm
    FxLine line_;
};

// A take's effects, one after the other
class FxChain
{
public:
    static constexpr std::size_t kFloats = kChainSlots * kFxLineFloats;
    void attach(float* floats) noexcept
    {
        for (auto& u : units_)
        {
            u.attach(floats);
            floats += kFxLineFloats;
        }
        attached_ = true;
    }
    void set(const FxSlots& slots) noexcept
    {
        for (std::size_t i = 0; i < units_.size(); ++i)
            units_[i].set(slots[i]);
    }
    void process(float* l, float* r, int frames, const FxClock& clock, double rate) noexcept
    {
        for (auto& u : units_)
            u.process(l, r, frames, clock, rate);
    }
    bool attached() const noexcept { return attached_; }
    bool rings() const noexcept { return units_[0].rings() || units_[1].rings() || units_[2].rings(); }
    void handOver(FxChain& to) noexcept
    {
        for (std::size_t i = 0; i < units_.size(); ++i)
            units_[i].handOver(to.units_[i]);
    }
    bool cuts(const FxSlots& slots) const noexcept
    {
        return units_[0].cuts(slots[0]) || units_[1].cuts(slots[1]) || units_[2].cuts(slots[2]);
    }
    void passBy() noexcept
    {
        for (auto& u : units_)
            u.passBy();
    }
    bool idle() const noexcept { return units_[0].idle() && units_[1].idle() && units_[2].idle(); }

private:
    std::array<FxUnit, kChainSlots> units_{};
    bool attached_ = false;
};
} // namespace engine
