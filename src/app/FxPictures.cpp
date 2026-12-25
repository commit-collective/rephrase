#include "app/FxPictures.h"

#include "app/FxKnobs.h"
#include "engine/FxShapes.h"

#include <algorithm>
#include <cmath>
#include <complex>
#include <numbers>

namespace app
{
namespace
{
namespace shape = engine::shape;
using engine::FxSlot;
using engine::FxType;
using gui::home::FxDraw;
using gui::home::FxLayer;
using gui::home::FxPicture;
using gui::home::FxSpan;
using gui::home::kFxPicturePx;

constexpr float kLine = 0.045f; // a curve's thickness, a share of the height
constexpr float kHalf = 0.46f;  // a full wave's height on either side of the middle
constexpr int kEchoBeats = 4, kRepeatBeats = 2;
constexpr float kReverbSeconds = 3;
constexpr float kLevelDb = 48;                 // a compressor's levels, from -48 dB to full scale
constexpr float kEqTopDb = 15, kEqLowDb = -33; // a little more than the knobs reach
constexpr float kRate = 44100;

float share(const FxSlot& s, int knob)
{
    return static_cast<float>(s.value[static_cast<std::size_t>(knob)]) / 100.0f;
}
float knob(const FxSlot& s, int knob)
{
    return static_cast<float>(s.value[static_cast<std::size_t>(knob)]);
}
FxSpan span(float a, float b)
{
    return {std::clamp(std::min(a, b), 0.0f, 1.0f), std::clamp(std::max(a, b), 0.0f, 1.0f)};
}

// A curve: `height` gives it, 0 to 1, at a place across the box, 0 to 1
template <typename Height> void curve(FxLayer& to, Height&& height)
{
    to.as = FxDraw::Line;
    for (int i = 0; i < kFxPicturePx; ++i)
    {
        const float at = height((static_cast<float>(i) + 0.5f) / kFxPicturePx);
        to[static_cast<std::size_t>(i)] = span(at - 0.5f * kLine, at + 0.5f * kLine);
    }
}
// The room between a curve and a level
template <typename Height> void area(FxLayer& to, float level, Height&& height)
{
    to.as = FxDraw::Area;
    for (int i = 0; i < kFxPicturePx; ++i)
        to[static_cast<std::size_t>(i)] = span(level, height((static_cast<float>(i) + 0.5f) / kFxPicturePx));
}
// A hit, two pixels wide: the left side up from the middle, the right side down
void hit(FxLayer& to, float at, float left, float right)
{
    const int x = static_cast<int>(std::lround(at * kFxPicturePx));
    for (int i = std::max(x, 0); i < std::min(x + 2, kFxPicturePx); ++i)
        to[static_cast<std::size_t>(i)] = span(0.5f - kHalf * right, 0.5f + kHalf * left);
}

// Four beats: the hit, then its echoes. PING-PONG moves them from side to side, as fx::Echo does.
void echo(FxPicture& p, const FxSlot& s)
{
    p.parts = kEchoBeats;
    p.base = 0.5f;
    const float amount = share(s, engine::kFxAmount), back = shape::echoBack(share(s, 1)), cross = share(s, 3);
    const float wet = shape::sendWet(amount), dry = shape::sendDry(amount);
    const auto step = static_cast<float>(engine::fxBeats(s) / kEchoBeats);
    hit(p.back, 0, dry, dry);
    float left = 1, right = 1 - cross;
    for (float at = step; at < 1 && std::max(left, right) > 0.02f; at += step)
    {
        hit(p.front, at, wet * left, wet * right);
        const float l = back * (left + cross * (right - left)), r = back * (right + cross * (left - right));
        left = l;
        right = r;
    }
}

// Three seconds: the hit, the wait before the reverb, and its tail
void reverb(FxPicture& p, const FxSlot& s)
{
    p.base = 0.5f;
    const float amount = share(s, engine::kFxAmount), wet = shape::sendWet(amount), dry = shape::sendDry(amount);
    p.front.as = FxDraw::Area;
    const float wait = knob(s, 2) / 1000.0f, fall = shape::reverbSeconds(share(s, 0));
    for (int i = 0; i < kFxPicturePx; ++i)
    {
        const float at = static_cast<float>(i) / kFxPicturePx * kReverbSeconds - wait;
        const float high = at < 0 ? 0 : wet * std::pow(10.0f, -3.0f * at / fall);
        if (high > 0.02f)
            p.front[static_cast<std::size_t>(i)] = span(0.5f - kHalf * high, 0.5f + kHalf * high);
    }
    hit(p.back, 0, dry, dry);
}

// Two beats: the hit, the space it leaves, and the hit again in it a beat later
void wash(FxPicture& p, const FxSlot& s, double beatsPerSecond)
{
    constexpr float kBeats = 2;
    p.parts = static_cast<int>(kBeats);
    p.base = 0.5f;
    p.front.as = FxDraw::Area;
    const float amount = share(s, engine::kFxAmount), wet = shape::washWet(amount) / shape::washWet(1);
    const float beat = 1.0f / static_cast<float>(beatsPerSecond > 0 ? beatsPerSecond : 2.0);
    const auto space = [](float seconds)
    { return seconds < 0 ? 0.0f : std::pow(10.0f, -3.0f * seconds / shape::kWashSeconds); };
    for (int i = 0; i < kFxPicturePx; ++i)
    {
        const float at = kBeats * beat * static_cast<float>(i) / kFxPicturePx;
        const float high = 0.7f * wet * (space(at) + shape::washEcho(amount) * space(at - beat));
        if (high > 0.02f)
            p.front[static_cast<std::size_t>(i)] = span(0.5f - kHalf * high, 0.5f + kHalf * high);
    }
    const float dry = shape::washDry(amount);
    hit(p.back, 0, dry, dry);
}

// Two beats: the piece held, and its rounds after it
void repeat(FxPicture& p, const FxSlot& s)
{
    p.parts = kRepeatBeats;
    p.back.as = p.front.as = FxDraw::Area;
    p.base = 0.5f;
    const auto size = static_cast<float>(engine::fxBeats(s) / kRepeatBeats);
    const float amount = share(s, engine::kFxAmount);
    for (int i = 0; i < kFxPicturePx; ++i)
    {
        const float round = static_cast<float>(i) / kFxPicturePx / size, in = round - std::floor(round);
        const float high = kHalf * (1.0f - 0.9f * in);
        if (round < 1)
            p.back[static_cast<std::size_t>(i)] = span(0.5f - high, 0.5f + high);
        else
            p.front[static_cast<std::size_t>(i)] = span(0.5f - amount * high, 0.5f + amount * high);
    }
}

// One round of the ducker: how much of the sound it lets through
void ducker(FxPicture& p, const FxSlot& s, double beatsPerSecond)
{
    const auto length = static_cast<float>(engine::fxBeats(s) / std::max(beatsPerSecond, 0.1));
    const auto gain = [&](float at)
    {
        const float down = shape::duck(at, length, knob(s, 1) / 1000.0f, share(s, 2), knob(s, 3));
        return 0.04f + 0.92f * (1.0f - share(s, engine::kFxAmount) * down);
    };
    area(p.back, 0, gain);
    curve(p.front, gain);
}

// One round of the sweep: a chorus's two sides, a flanger's delay, a phaser's middle from low to high
void sweep(FxPicture& p, const FxSlot& s)
{
    const float depth = share(s, 1);
    if (s.type == FxType::Chorus)
    {
        const auto side = [&](float at) { return shape::chorusMs(depth, shape::wave(at)) / 24.0f; };
        curve(p.back, [&](float at) { return side(at + 0.5f * share(s, 2)); });
        curve(p.front, side);
    }
    else if (s.type == FxType::Flanger)
    {
        const float most = shape::flangerMs(1, 1, 1);
        curve(p.front, [&](float at) { return shape::flangerMs(share(s, 3), depth, shape::wave(at)) / most; });
    }
    else
    {
        const float low = shape::phaserHz(0, 1, -1), octaves = std::log2(shape::phaserHz(1, 1, 1) / low);
        curve(p.front, [&](float at)
              { return std::log2(shape::phaserHz(share(s, 3), depth, shape::wave(at)) / low) / octaves; });
    }
}

// A wave as it came in, and what the drive or the lo-fi makes of it
void bent(FxPicture& p, const FxSlot& s)
{
    constexpr float kRounds = 1.5f;
    p.base = 0.5f;
    const bool drive = s.type == FxType::Drive;
    const float in = drive ? 0.35f : 0.85f, amount = share(s, engine::kFxAmount);
    // The drive's own level goes down as it bends more. Without that, and with LEVEL at half its dB, the bend fills
    // the box.
    const float gain = shape::dbGain(knob(s, 0)), out = 0.5f * shape::dbGain(0.5f * knob(s, 2));
    const float steps = drive ? 1.0f : shape::bitSteps(s.value[0]);
    const float held = 0.5f * knob(s, 1) / kFxPicturePx; // of a lo-fi, 1 to 32 samples
    const auto dry = [&](float at) { return in * shape::wave(at * kRounds); };
    const auto wet = [&](float at)
    { return drive ? out * shape::soft(gain * dry(at)) : shape::coarse(dry(std::floor(at / held) * held), steps); };
    curve(p.back, [&](float at) { return 0.5f + kHalf * dry(at); });
    curve(p.front, [&](float at) { return 0.5f + kHalf * (dry(at) + amount * (wet(at) - dry(at))); });
}

// 20 Hz to 20 kHz, and how much louder or quieter each part gets
void eq(FxPicture& p, const FxSlot& s)
{
    const auto height = [](float db) { return (db - kEqLowDb) / (kEqTopDb - kEqLowDb); };
    const std::array<shape::Biquad, 3> bands{shape::eqBand(-1, shape::kEqLowHz, knob(s, 0), kRate),
                                             shape::eqBand(0, knob(s, 3), knob(s, 1), kRate),
                                             shape::eqBand(1, shape::kEqHighHz, knob(s, 2), kRate)};
    const auto gain = [&](float at)
    {
        const float hz = 20.0f * std::pow(1000.0f, at);
        const auto z = std::polar(1.0f, -2.0f * std::numbers::pi_v<float> * hz / kRate);
        std::complex<float> through = 1;
        for (const auto& b : bands)
            through *= (b.b0 + z * (b.b1 + z * b.b2)) / (1.0f + z * (b.a1 + z * b.a2));
        const float level = std::abs(1.0f + share(s, engine::kFxAmount) * (through - 1.0f));
        return height(20.0f * std::log10(std::max(level, 1e-3f)));
    };
    p.base = height(0);
    area(p.back, p.base, gain);
    curve(p.front, gain);
}

// The level that comes in from left to right, and the one that goes out from low to high
void compressor(FxPicture& p, const FxSlot& s)
{
    curve(p.back, [](float at) { return at; });
    curve(p.front,
          [&](float at)
          {
              const float in = kLevelDb * (at - 1);
              const float gain = shape::dbGain(shape::compressorDb(in, knob(s, 0), engine::fxRatio(s)));
              const float mixed = 1 + share(s, engine::kFxAmount) * (gain - 1);
              return 1 + (in + 20.0f * std::log10(std::max(mixed, 1e-3f))) / kLevelDb;
          });
}
} // namespace

FxPicture fxPicture(const FxSlot& slot, double beatsPerSecond)
{
    const FxSlot s = engine::fittedFx(slot);
    FxPicture p;
    switch (s.type)
    {
    case FxType::Echo:
        echo(p, s);
        break;
    case FxType::Reverb:
        reverb(p, s);
        break;
    case FxType::Repeat:
        repeat(p, s);
        break;
    case FxType::Ducker:
        ducker(p, s, beatsPerSecond);
        break;
    case FxType::Chorus:
    case FxType::Flanger:
    case FxType::Phaser:
        sweep(p, s);
        break;
    case FxType::Drive:
    case FxType::LoFi:
        bent(p, s);
        break;
    case FxType::Eq:
        eq(p, s);
        break;
    case FxType::Compressor:
        compressor(p, s);
        break;
    case FxType::Wash:
        wash(p, s, beatsPerSecond);
        break;
    case FxType::None:
    case FxType::Count:
        break;
    }
    return p;
}

void FxPictures::show(gui::home::FxTile& tile, std::size_t at, const FxSlot& s, const FxNow& now)
{
    auto& d = drawn_[at];
    // The tempo a deck reports moves a little all the time
    if (d.slot != s || std::fabs(d.beatsPerSecond - now.beatsPerSecond) > 0.005 * now.beatsPerSecond)
    {
        if (d.slot.type != s.type)
            d.phase = 0;
        d.slot = s;
        d.beatsPerSecond = now.beatsPerSecond;
        d.picture = fxPicture(s, now.beatsPerSecond);
    }
    tile = fxTile(s);
    tile.picture = d.picture;
    const double beats = engine::fxBeats(s);
    if (s.type == FxType::Ducker)
        tile.marker = static_cast<float>(now.beat / beats - std::floor(now.beat / beats));
    else if (s.type == FxType::Chorus || s.type == FxType::Flanger || s.type == FxType::Phaser)
    {
        const double speed =
            s.type == FxType::Chorus ? static_cast<double>(shape::chorusHz(share(s, 0))) : now.beatsPerSecond / beats;
        d.phase += speed * now.seconds;
        d.phase -= std::floor(d.phase);
        tile.marker = static_cast<float>(d.phase);
    }
}
} // namespace app
