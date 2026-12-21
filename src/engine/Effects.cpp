#include "engine/Effects.h"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <numbers>

namespace engine
{
namespace
{
// Times in beats: what the screen shows and what they are
constexpr const char* kDelayNames[] = {"1/8", "1/4", "1/3", "1/2", "2/3", "3/4", "1"};
constexpr double kDelayBeats[] = {1.0 / 8, 1.0 / 4, 1.0 / 3, 1.0 / 2, 2.0 / 3, 3.0 / 4, 1};
constexpr const char* kRepeatNames[] = {"1/8", "1/4", "1/2", "1"};
constexpr double kRepeatBeats[] = {1.0 / 8, 1.0 / 4, 1.0 / 2, 1};
constexpr const char* kDuckNames[] = {"1/4", "1/2", "1", "2", "4"}; // all of them fit a bar evenly
constexpr double kDuckBeats[] = {1.0 / 4, 1.0 / 2, 1, 2, 4};
constexpr const char* kSweepNames[] = {"1/2", "1", "2", "4", "8", "16", "32"};
constexpr double kSweepBeats[] = {1.0 / 2, 1, 2, 4, 8, 16, 32};
constexpr const char* kRatioNames[] = {"2:1", "4:1", "8:1", "20:1"};
constexpr float kRatios[] = {2, 4, 8, 20};
static_assert(std::size(kDelayNames) == std::size(kDelayBeats) && std::size(kRepeatNames) == std::size(kRepeatBeats) &&
              std::size(kDuckNames) == std::size(kDuckBeats) && std::size(kSweepNames) == std::size(kSweepBeats) &&
              std::size(kRatioNames) == std::size(kRatios));

template <std::size_t N>
constexpr FxParam named(const char* name, const char* unit, const char* const (&list)[N], int def)
{
    return {name, unit, 0, static_cast<int>(N) - 1, def, list};
}
constexpr FxParam percent(const char* name, int def)
{
    return {name, "%", 0, 100, def, nullptr};
}
constexpr FxParam tone()
{
    return {"TONE", "", -50, 50, 0, nullptr};
}

// In the enum's order
constexpr std::array<FxDef, static_cast<std::size_t>(FxType::Count)> kDefs{{
    {"NONE", "none", false, true, {}},
    {"ECHO",
     "echo",
     true,
     true,
     {{named("TIME", "BEAT", kDelayNames, 5), percent("FEEDBACK", 50), tone(), percent("PING-PONG", 0),
       percent("AMOUNT", 35)}}},
    {"REVERB",
     "reverb",
     true,
     true,
     {{percent("DECAY", 50),
       tone(),
       {"PRE-DELAY", "MS", 0, 100, 10, nullptr},
       percent("WIDTH", 100),
       percent("AMOUNT", 30)}}},
    {"REPEAT", "repeat", true, false, {{named("SIZE", "BEAT", kRepeatNames, 1), {}, {}, {}, percent("AMOUNT", 100)}}},
    {"DUCKER",
     "ducker",
     true,
     true,
     {{named("RATE", "BEAT", kDuckNames, 2),
       {"ATTACK", "MS", 1, 50, 5, nullptr},
       {"RELEASE", "%", 5, 100, 60, nullptr},
       {"CURVE", "", -50, 50, 0, nullptr},
       percent("AMOUNT", 80)}}},
    {"CHORUS",
     "chorus",
     false,
     true,
     {{percent("SPEED", 30), percent("DEPTH", 40), percent("WIDTH", 100), {}, percent("AMOUNT", 50)}}},
    {"FLANGER",
     "flanger",
     false,
     true,
     {{named("RATE", "BEAT", kSweepNames, 4),
       percent("DEPTH", 70),
       {"FEEDBACK", "%", -90, 90, 50, nullptr},
       percent("DELAY", 20),
       percent("AMOUNT", 50)}}},
    {"PHASER",
     "phaser",
     false,
     true,
     {{named("RATE", "BEAT", kSweepNames, 4),
       percent("DEPTH", 70),
       {"FEEDBACK", "%", 0, 90, 40, nullptr},
       percent("CENTER", 50),
       percent("AMOUNT", 50)}}},
    {"DRIVE",
     "drive",
     false,
     true,
     {{{"DRIVE", "DB", 0, 40, 12, nullptr}, tone(), {"LEVEL", "DB", -24, 12, 0, nullptr}, {}, percent("AMOUNT", 100)}}},
    {"LO-FI",
     "lofi",
     false,
     true,
     {{{"BITS", "", 3, 16, 10, nullptr}, {"REDUCE", "", 1, 32, 4, nullptr}, tone(), {}, percent("AMOUNT", 100)}}},
    {"EQ",
     "eq",
     false,
     true,
     {{{"LOW", "DB", -30, 12, 0, nullptr},
       {"MID", "DB", -30, 12, 0, nullptr},
       {"HIGH", "DB", -30, 12, 0, nullptr},
       {"MID FREQ", "HZ", 200, 6000, 1000, nullptr},
       percent("AMOUNT", 100)}}},
    {"COMP",
     "comp",
     false,
     true,
     {{{"THRESHOLD", "DB", -40, 0, -18, nullptr},
       named("RATIO", "", kRatioNames, 1),
       {"ATTACK", "MS", 1, 100, 10, nullptr},
       {"RELEASE", "MS", 20, 500, 120, nullptr},
       percent("AMOUNT", 100)}}},
}};

constexpr int kBlock = 32;            // the knobs and the sweeps move in steps of this, straight in between
constexpr float kSilence = 3e-5f;     // -90 dB
constexpr float kFadeFrames = 192;    // an effect comes in and goes over about 4 ms
constexpr std::uint32_t kSeam = 96;   // a repeat's crossfades
constexpr std::uint32_t kWarm = 1024; // a chorus or a flanger is heard once its delay holds sound, 23 ms on
constexpr int kEchoFade = 1024;       // from one echo time to another

float dbGain(float db) noexcept
{
    return std::pow(10.0f, db / 20.0f);
}
// The share a one-pole filter moves by each frame
float poleOf(float hz, float rate) noexcept
{
    return 1.0f - std::exp(-2.0f * std::numbers::pi_v<float> * hz / rate);
}
// Straight when quiet, never past 1
float soft(float x) noexcept
{
    x = std::clamp(x, -3.0f, 3.0f);
    const float s = x * x;
    return x * (27.0f + s) / (27.0f + 9.0f * s);
}
// The frames of `beats`, halved until the line holds them: a very slow tempo repeats faster, still on the beat
float framesOf(double beats, const FxClock& clock, std::uint32_t most) noexcept
{
    double f = beats / std::max(clock.perFrame, 1e-9);
    while (f > static_cast<double>(most))
        f /= 2;
    return static_cast<float>(std::max(f, 1.0));
}
// A sweep's place, 0 to 1, moved on by a block
float advanced(float& phase, double step) noexcept
{
    phase += static_cast<float>(step);
    phase -= std::floor(phase);
    return phase;
}
float wave(float phase) noexcept
{
    return std::sin(2.0f * std::numbers::pi_v<float> * phase);
}
float peakOf(const float* l, const float* r, int frames) noexcept
{
    float p = 0;
    for (int i = 0; i < frames; ++i)
        p = std::max(p, std::max(std::fabs(l[i]), std::fabs(r[i])));
    return p;
}
// Half way, both what came in and the effect are whole. Below it the effect goes, above it what came in.
void sendMix(FxGlide& dry, FxGlide& wet, const FxBlock& b) noexcept
{
    const float a = b.share(kFxAmount);
    dry.to(b.on ? std::min(1.0f, 2.0f - 2.0f * a) : 1.0f, b.frames);
    wet.to(std::min(1.0f, 2.0f * a), b.frames);
}
} // namespace

const FxDef& fxDef(FxType type) noexcept
{
    const auto i = static_cast<std::size_t>(type);
    return kDefs[i < kDefs.size() ? i : 0];
}

FxSlot freshFx(FxType type) noexcept
{
    FxSlot s;
    s.type = type;
    for (std::size_t k = 0; k < s.value.size(); ++k)
        s.value[k] = static_cast<std::int16_t>(fxDef(type).params[k].def);
    return s;
}

FxSlot fittedFx(const FxSlot& s) noexcept
{
    FxSlot f = s;
    if (f.type >= FxType::Count)
        f = {};
    for (std::size_t k = 0; k < f.value.size(); ++k)
    {
        const auto& p = fxDef(f.type).params[k];
        f.value[k] = static_cast<std::int16_t>(std::clamp<int>(f.value[k], p.min, p.max));
    }
    return f;
}

void FxTone::set(float tone, float rate, int frames) noexcept
{
    // A little of the lowest end always goes, so nothing builds up at 0 Hz in an echo
    const float dark = tone < 0 ? -tone / 50.0f : 0.0f, thin = tone > 0 ? tone / 50.0f : 0.0f;
    low_.to(dark > 0 ? poleOf(18000.0f * std::pow(300.0f / 18000.0f, dark), rate) : 1.0f, frames);
    high_.to(poleOf(5.0f * std::pow(3000.0f / 5.0f, thin), rate), frames);
}

namespace fx
{
void Echo::run(const FxBlock& b) noexcept
{
    const float target = framesOf(kDelayBeats[b.pick(0)], b.clock, kFxLineFrames - 2);
    if (ago_ == 0)
        ago_ = target;
    // Another time fades in. The tempo's small moves are followed, as tape would.
    float step = 0;
    if (fade_ == 0 && std::fabs(target - ago_) > 0.02f * ago_)
    {
        oldAgo_ = ago_;
        ago_ = target;
        fade_ = kEchoFade;
    }
    else if (fade_ == 0)
        step = 0.05f * (target - ago_) / static_cast<float>(b.frames);
    send_.to(b.on ? 1.0f : 0.0f, b.frames);
    sendMix(dry_, wet_, b);
    back_.to(0.98f * b.share(1), b.frames);
    tone_.set(b.knob(2), b.rate, b.frames);
    cross_.to(b.share(3), b.frames);
    for (int i = 0; i < b.frames; ++i)
    {
        ago_ += step;
        float l, r;
        b.line.between(ago_, l, r);
        if (fade_ > 0)
        {
            const float old = static_cast<float>(fade_--) / static_cast<float>(kEchoFade);
            float l0, r0;
            b.line.between(oldAgo_, l0, r0);
            l += old * (l0 - l);
            r += old * (r0 - r);
        }
        tone_.run(l, r);
        const float send = send_.next(), back = back_.next(), c = cross_.next();
        const float inL = send * b.l[i], inR = send * b.r[i];
        // PING-PONG: more of what comes in starts on the left, and more of each echo changes sides
        b.line.push(soft(inL + c * 0.5f * (inR - inL) + back * (l + c * (r - l))),
                    soft((1.0f - c) * inR + back * (r + c * (l - r))));
        const float dry = dry_.next(), wet = wet_.next();
        b.l[i] = dry * b.l[i] + wet * l;
        b.r[i] = dry * b.r[i] + wet * r;
    }
}

// Four diffusers, then eight delays that feed each other through a Hadamard matrix. All mono, one after the other in
// the line's memory, each a power of two long.
void Reverb::run(const FxBlock& b) noexcept
{
    constexpr std::uint32_t kPre = 8192, kDiffuse = 1024, kLong = 4096;
    constexpr std::array<std::uint32_t, 4> diffuse{142, 107, 379, 277};
    constexpr std::array<std::uint32_t, kLines> longs{1123, 1361, 1597, 1867, 2137, 2467, 2797, 3181};
    static_assert(kPre + diffuse.size() * kDiffuse + kLines * kLong <= kFxLineFloats);

    send_.to(b.on ? 1.0f : 0.0f, b.frames);
    sendMix(dry_, wet_, b);
    tone_.set(b.knob(1), b.rate, b.frames);
    pre_.to(1.0f + b.knob(2) * b.rate / 1000.0f, b.frames);
    width_.to(b.share(3), b.frames);
    const float seconds = 0.3f * std::pow(40.0f, b.share(0)); // to fall 60 dB
    std::array<float, kLines> back{};
    for (std::size_t k = 0; k < kLines; ++k)
        back[k] = std::pow(10.0f, -3.0f * static_cast<float>(longs[k]) / (seconds * b.rate)) * 0.35355339f;
    const float damp = poleOf(7000.0f * std::pow(2.0f, b.knob(1) / 25.0f), b.rate);

    float* const pre = b.line.data();
    float* const mid = pre + kPre;
    float* const tank = mid + diffuse.size() * kDiffuse;
    const auto read = [&](const float* from, std::uint32_t size, std::uint32_t ago)
    { return ago <= written_ ? from[(pos_ - ago) & (size - 1)] : 0.0f; };
    for (int i = 0; i < b.frames; ++i)
    {
        float in = send_.next() * 0.5f * (b.l[i] + b.r[i]), same = in;
        tone_.run(in, same);
        pre[pos_ & (kPre - 1)] = in;
        const float ago = pre_.next();
        const auto whole = static_cast<std::uint32_t>(ago);
        // One frame late at least, so the frame just written is never needed
        const float a0 = read(pre, kPre, whole);
        float x = a0 + (ago - static_cast<float>(whole)) * (read(pre, kPre, whole + 1) - a0);
        for (std::size_t k = 0; k < diffuse.size(); ++k)
        {
            float* const at = mid + k * kDiffuse;
            const float held = read(at, kDiffuse, diffuse[k]);
            const float w = x + 0.6f * held;
            at[pos_ & (kDiffuse - 1)] = w;
            x = held - 0.6f * w;
        }
        std::array<float, kLines> s;
        for (std::size_t k = 0; k < kLines; ++k)
        {
            damp_[k] += damp * (read(tank + k * kLong, kLong, longs[k]) - damp_[k]);
            s[k] = damp_[k];
        }
        const float l = 0.6f * (s[0] - s[2] + s[4] - s[6]), r = 0.6f * (s[1] - s[3] + s[5] - s[7]);
        for (std::size_t half = kLines / 2; half > 0; half /= 2)
            for (std::size_t k = 0; k < kLines; k += 2 * half)
                for (std::size_t j = k; j < k + half; ++j)
                {
                    const float p = s[j], q = s[j + half];
                    s[j] = p + q;
                    s[j + half] = p - q;
                }
        for (std::size_t k = 0; k < kLines; ++k)
            tank[k * kLong + (pos_ & (kLong - 1))] = x + back[k] * s[k];
        ++pos_;
        written_ += written_ < kPre ? 1 : 0;
        const float middle = 0.5f * (l + r), side = 0.5f * width_.next() * (l - r);
        const float dry = dry_.next(), wet = wet_.next();
        b.l[i] = dry * b.l[i] + wet * (middle + side);
        b.r[i] = dry * b.r[i] + wet * (middle - side);
    }
}

// The last `size` frames before it began, round and round, each round's end faded into what came before its start
void Repeat::loop(const FxLine& line, std::uint32_t size, float& l, float& r) const noexcept
{
    const std::uint32_t at = played_ % size;
    line.at(size - at, l, r);
    if (at + kSeam > size)
    {
        const float k = static_cast<float>(at + kSeam - size) / static_cast<float>(kSeam);
        float l1, r1;
        line.at(2 * size - at, l1, r1);
        l += k * (l1 - l);
        r += k * (r1 - r);
    }
}

void Repeat::run(const FxBlock& b) noexcept
{
    const auto size =
        static_cast<std::uint32_t>(std::lround(framesOf(kRepeatBeats[b.pick(0)], b.clock, kFxLineFrames - kSeam)));
    const bool enough = b.line.written() >= size + kSeam;
    release_ = b.on ? 0 : release_ + b.frames;
    if (looping_ && static_cast<float>(release_) > kFadeFrames + kBlock)
    {
        looping_ = false;
        b.line.forget(); // what it held is not what came just before from now on
    }
    if (! looping_ && b.on && enough)
    {
        looping_ = true;
        played_ = 0;
        fade_ = 0;
        size_ = size;
        pick_ = b.pick(0);
    }
    else if (looping_ && b.on && pick_ != b.pick(0) && enough && fade_ == 0)
    {
        pick_ = b.pick(0);
        oldSize_ = size_;
        size_ = size;
        fade_ = static_cast<int>(kSeam);
    }
    for (int i = 0; i < b.frames; ++i)
    {
        if (! looping_)
        {
            b.line.push(b.l[i], b.r[i]);
            continue;
        }
        float l, r;
        loop(b.line, size_, l, r);
        if (fade_ > 0)
        {
            const float old = static_cast<float>(fade_--) / static_cast<float>(kSeam);
            float l0, r0;
            loop(b.line, oldSize_, l0, r0);
            l += old * (l0 - l);
            r += old * (r0 - r);
        }
        const float in = played_ < kSeam ? static_cast<float>(played_) / static_cast<float>(kSeam) : 1.0f;
        b.l[i] += in * (l - b.l[i]);
        b.r[i] += in * (r - b.r[i]);
        ++played_;
    }
}

// Pushed down on the beat, then let back up over its release
void Ducker::run(const FxBlock& b) noexcept
{
    const double cycle = kDuckBeats[b.pick(0)];
    const double beat = b.clock.beat + b.frames * b.clock.perFrame;
    const double part = beat / cycle - std::floor(beat / cycle);
    const auto length = static_cast<float>(cycle / std::max(b.clock.perFrame, 1e-9)); // frames
    const float at = static_cast<float>(part) * length;
    const float attack = std::min(b.knob(1) * b.rate / 1000.0f, 0.5f * length);
    const float release = std::min(b.share(2) * length, length - attack);
    float down = 0;
    if (at < attack)
        down = at / attack;
    else if (at < attack + release)
        down = std::pow(1.0f - (at - attack) / release, std::exp2(b.knob(3) / 25.0f));
    const float target = 1.0f - b.share(kFxAmount) * down;
    const float step = (target - gain_) / static_cast<float>(b.frames);
    for (int i = 0; i < b.frames; ++i)
    {
        gain_ += step;
        b.l[i] *= gain_;
        b.r[i] *= gain_;
    }
    gain_ = target;
}

void Chorus::run(const FxBlock& b) noexcept
{
    const float hz = 0.05f * std::pow(100.0f, b.share(0));
    const float p = advanced(phase_, static_cast<double>(hz * static_cast<float>(b.frames) / b.rate));
    const float ms = b.rate / 1000.0f, reach = 7.0f * b.share(1);
    left_.to(ms * (12.0f + reach * wave(p)), b.frames, 1.0f);
    right_.to(ms * (12.0f + reach * wave(p + 0.5f * b.share(2))), b.frames, 1.0f);
    for (int i = 0; i < b.frames; ++i)
    {
        float l, r, other;
        b.line.push(b.l[i], b.r[i]);
        b.line.between(left_.next(), l, other);
        b.line.between(right_.next(), other, r);
        b.l[i] = l;
        b.r[i] = r;
    }
}

void Flanger::run(const FxBlock& b) noexcept
{
    const float p = advanced(phase_, b.frames * b.clock.perFrame / kSweepBeats[b.pick(0)]);
    const float ms = 0.3f + 8.0f * b.share(3) * b.share(3) + 2.5f * b.share(1) * (1.0f + wave(p));
    ago_.to(std::max(1.0f, ms * b.rate / 1000.0f), b.frames, 1.0f);
    back_.to(b.share(2), b.frames);
    for (int i = 0; i < b.frames; ++i)
    {
        float l, r;
        b.line.between(ago_.next(), l, r);
        const float back = back_.next();
        b.line.push(soft(b.l[i] + back * l), soft(b.r[i] + back * r));
        b.l[i] = l;
        b.r[i] = r;
    }
}

void Phaser::run(const FxBlock& b) noexcept
{
    const float p = advanced(phase_, b.frames * b.clock.perFrame / kSweepBeats[b.pick(0)]);
    const float hz = 200.0f * std::pow(20.0f, b.share(3)) * std::exp2(2.0f * b.share(1) * wave(p));
    const float t = std::tan(std::numbers::pi_v<float> * std::min(hz / b.rate, 0.45f));
    turn_.to((t - 1.0f) / (t + 1.0f), b.frames, 1.0f);
    back_.to(b.share(2), b.frames);
    for (int i = 0; i < b.frames; ++i)
    {
        const float turn = turn_.next(), back = back_.next();
        for (std::size_t side = 0; side < 2; ++side)
        {
            float& out = side == 0 ? b.l[i] : b.r[i];
            float x = soft(out + back * last_[side]);
            for (float& s : held_[side])
            {
                const float y = turn * x + s;
                s = x - turn * y;
                x = y;
            }
            last_[side] = x;
            out = x;
        }
    }
}

void Drive::run(const FxBlock& b) noexcept
{
    const float gain = dbGain(b.knob(0));
    in_.to(gain, b.frames);
    out_.to(dbGain(b.knob(2)) / std::sqrt(gain), b.frames); // louder in, about as loud out
    tone_.set(b.knob(1), b.rate, b.frames);
    for (int i = 0; i < b.frames; ++i)
    {
        const float in = in_.next(), out = out_.next();
        b.l[i] = out * soft(in * b.l[i]);
        b.r[i] = out * soft(in * b.r[i]);
        tone_.run(b.l[i], b.r[i]);
    }
}

void LoFi::run(const FxBlock& b) noexcept
{
    const auto steps = static_cast<float>(1 << (b.pick(0) - 1));
    const auto coarse = [steps](float x)
    {
        return static_cast<float>(static_cast<int>(std::clamp(x, -4.0f, 4.0f) * steps + (x < 0 ? -0.5f : 0.5f))) /
               steps;
    };
    tone_.set(b.knob(2), b.rate, b.frames);
    for (int i = 0; i < b.frames; ++i)
    {
        if (--held_ <= 0)
        {
            held_ = b.pick(1);
            l_ = coarse(b.l[i]);
            r_ = coarse(b.r[i]);
        }
        b.l[i] = l_;
        b.r[i] = r_;
        tone_.run(b.l[i], b.r[i]);
    }
}

// The usual second-order shelves and bell (R. Bristow-Johnson's audio EQ cookbook)
void Eq::shape(Band& band, int kind, float hz, float rate) const noexcept
{
    const float db = band.db.now();
    if (band.setHz == hz && band.setDb == db)
        return;
    band.setHz = hz;
    band.setDb = db;
    const float a = std::pow(10.0f, db / 40.0f), w = 2.0f * std::numbers::pi_v<float> * hz / rate;
    const float c = std::cos(w), alpha = std::sin(w) / (2.0f * 0.7071f);
    float b0, b1, b2, a0, a1, a2;
    if (kind == 0)
    {
        b0 = 1 + alpha * a;
        b1 = a1 = -2 * c;
        b2 = 1 - alpha * a;
        a0 = 1 + alpha / a;
        a2 = 1 - alpha / a;
    }
    else
    {
        const auto s = static_cast<float>(kind);
        const float k = 2.0f * std::sqrt(a) * alpha;
        b0 = a * ((a + 1) + s * (a - 1) * c + k);
        b1 = -s * 2 * a * ((a - 1) + s * (a + 1) * c);
        b2 = a * ((a + 1) + s * (a - 1) * c - k);
        a0 = (a + 1) - s * (a - 1) * c + k;
        a1 = s * 2 * ((a - 1) - s * (a + 1) * c);
        a2 = (a + 1) - s * (a - 1) * c - k;
    }
    band.b0 = b0 / a0;
    band.b1 = b1 / a0;
    band.b2 = b2 / a0;
    band.a1 = a1 / a0;
    band.a2 = a2 / a0;
}

void Eq::Band::run(float* x, int side, int frames) noexcept
{
    float z1 = s1[static_cast<std::size_t>(side)], z2 = s2[static_cast<std::size_t>(side)];
    for (int i = 0; i < frames; ++i)
    {
        const float in = x[i], out = b0 * in + z1;
        z1 = b1 * in - a1 * out + z2;
        z2 = b2 * in - a2 * out;
        x[i] = out;
    }
    s1[static_cast<std::size_t>(side)] = z1;
    s2[static_cast<std::size_t>(side)] = z2;
}

void Eq::run(const FxBlock& b) noexcept
{
    hz_.to(b.knob(3), b.frames);
    hz_.skip(b.frames);
    for (std::size_t k = 0; k < bands_.size(); ++k)
    {
        auto& band = bands_[k];
        band.db.to(b.knob(static_cast<int>(k)), b.frames);
        band.db.skip(b.frames);
        shape(band, static_cast<int>(k) - 1, k == 0 ? 220.0f : k == 1 ? hz_.now() : 3500.0f, b.rate);
        band.run(b.l, 0, b.frames);
        band.run(b.r, 1, b.frames);
    }
}

void Compressor::run(const FxBlock& b) noexcept
{
    const auto frames = static_cast<float>(b.frames);
    const float peak = peakOf(b.l, b.r, b.frames);
    const float ms = b.knob(peak > level_ ? 2 : 3);
    level_ += (peak - level_) * (1.0f - std::exp(-frames * 1000.0f / (ms * b.rate)));
    const float threshold = b.knob(0), slope = 1.0f - 1.0f / kRatios[b.pick(1)];
    const float over = 20.0f * std::log10(std::max(level_, 1e-6f)) - threshold;
    const float target = dbGain(-slope * std::max(over, 0.0f) - 0.5f * slope * threshold); // half of it made up for
    if (! begun_)
        gain_ = target;
    begun_ = true;
    const float step = (target - gain_) / frames;
    for (int i = 0; i < b.frames; ++i)
    {
        gain_ += step;
        b.l[i] *= gain_;
        b.r[i] *= gain_;
    }
    gain_ = target;
}
} // namespace fx

// No effect throws as it is made, so the variant always holds one
// NOLINTNEXTLINE(bugprone-exception-escape)
void FxUnit::start(FxType type) noexcept
{
    switch (type)
    {
    case FxType::Echo:
        effect_.emplace<fx::Echo>();
        break;
    case FxType::Reverb:
        effect_.emplace<fx::Reverb>();
        break;
    case FxType::Repeat:
        effect_.emplace<fx::Repeat>();
        break;
    case FxType::Ducker:
        effect_.emplace<fx::Ducker>();
        break;
    case FxType::Chorus:
        effect_.emplace<fx::Chorus>();
        break;
    case FxType::Flanger:
        effect_.emplace<fx::Flanger>();
        break;
    case FxType::Phaser:
        effect_.emplace<fx::Phaser>();
        break;
    case FxType::Drive:
        effect_.emplace<fx::Drive>();
        break;
    case FxType::LoFi:
        effect_.emplace<fx::LoFi>();
        break;
    case FxType::Eq:
        effect_.emplace<fx::Eq>();
        break;
    case FxType::Compressor:
        effect_.emplace<fx::Compressor>();
        break;
    case FxType::None:
    case FxType::Count:
        effect_.emplace<fx::None>();
        break;
    }
    line_.forget();
    blend_ = 0;
    quiet_ = 0;
    fed_ = 0;
    asleep_ = false;
}

void FxUnit::handOver(FxUnit& to) noexcept
{
    const FxLine spare = to.line_;
    to = *this;
    line_ = spare;
    line_.forget();
    // Those that play from the memory begin again, the others go on as they are
    if (rings() || type() == FxType::Chorus || type() == FxType::Flanger)
        start(type());
}

// NOLINTNEXTLINE(bugprone-exception-escape)
void FxUnit::process(float* l, float* r, int frames, const FxClock& clock, double rate) noexcept
{
    if (! line_.attached())
        return;
    for (int done = 0; done < frames;)
    {
        const int n = std::min(frames - done, kBlock);
        float *const x = l + done, *const y = r + done;
        const FxClock now{clock.beat + done * clock.perFrame, clock.perFrame};
        done += n;
        if (wanted_.type != type() && (blend_ == 0 || asleep_))
            start(wanted_.type);
        const FxType kind = type();
        if (kind == FxType::None)
            return;
        const bool leaving = wanted_.type != kind;
        if (! leaving)
            slot_ = wanted_;
        const float in = peakOf(x, y, n);
        // An echo and a reverb mix themselves, on or off, and a ducker's amount is its depth
        const bool sends = kind == FxType::Echo || kind == FxType::Reverb;
        const bool rings = sends && ! on_; // only what is left of it sounds, whatever comes in
        if (asleep_ && (in < kSilence || rings))
            continue;
        asleep_ = false;

        float target = 0;
        if (! leaving && (on_ || sends))
            target = sends || kind == FxType::Ducker ? 1.0f : static_cast<float>(slot_.value[kFxAmount]) / 100.0f;
        const bool fills = (kind == FxType::Chorus || kind == FxType::Flanger) && fed_ < kWarm;
        if (blend_ == 0 && target == 0 && kind != FxType::Repeat)
            continue;
        std::array<float, kBlock> dryL, dryR;
        if (fills)
            target = 0;
        const bool whole = blend_ == 1 && target == 1 && ! rings;
        if (! whole)
        {
            std::copy(x, x + n, dryL.begin());
            std::copy(y, y + n, dryR.begin());
        }
        // Its first block counts as off, so what goes into an echo in the middle of a sound fades in
        const FxBlock block{x, y, n, slot_, on_ && fed_ > 0, now, static_cast<float>(rate), line_};
        std::visit([&](auto& e) { e.run(block); }, effect_);
        fed_ = std::min(fed_ + static_cast<std::uint32_t>(n), kWarm);
        float left = 0; // of what it adds
        if (! whole)
        {
            const float most = static_cast<float>(n) / kFadeFrames;
            const float to = blend_ + std::clamp(target - blend_, -most, most);
            const float step = (to - blend_) / static_cast<float>(n);
            for (int i = 0; i < n; ++i)
            {
                blend_ += step;
                const auto k = static_cast<std::size_t>(i);
                x[i] = dryL[k] + blend_ * (x[i] - dryL[k]);
                y[i] = dryR[k] + blend_ * (y[i] - dryR[k]);
                left = std::max(left, std::max(std::fabs(x[i] - dryL[k]), std::fabs(y[i] - dryR[k])));
            }
            blend_ = to;
        }
        // Silent for as long as its longest delay: it rests, and starts afresh with the next sound
        const bool silent = rings ? left < kSilence : in < kSilence && peakOf(x, y, n) < kSilence;
        quiet_ = silent ? quiet_ + static_cast<std::uint32_t>(n) : 0;
        if (quiet_ >= kFxLineFrames && kind != FxType::Repeat && ! leaving)
        {
            start(kind);
            blend_ = target;
            fed_ = kWarm; // its delay holds the silence there was
            asleep_ = true;
        }
    }
}
} // namespace engine
