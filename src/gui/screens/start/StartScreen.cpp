#include "gui/screens/start/StartScreen.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace gui::start
{
namespace
{
constexpr float kCanvasWidth = tokens::canvasWidth;

// The mark: two open rings and a dot, as in the Commit Collective's logo, which is 1000 x 480
constexpr float kMarkWidth = 104, kUnit = kMarkWidth / 1000;
constexpr float kRing = 180 * kUnit, kThick = 120 * kUnit, kDot = 60 * kUnit, kMarkTall = 480 * kUnit;
constexpr float kLeftRing = 240 * kUnit, kRightRing = 600 * kUnit, kDotAt = 940 * kUnit;
constexpr float kQuarterOpen = 270; // degrees a ring is drawn

constexpr float kBaseline = 225;
constexpr float kNameGap = 7, kNameSlide = 60;
constexpr float kNameMiddle = 35; // of its capital, above the baseline

// The waves: a block of bars a beat
constexpr int kBeats = 4, kBars = 25;
constexpr float kBarStep = 5, kBar = 3, kWaveMiddle = 320;
constexpr float kBlock = kBars * kBarStep - (kBarStep - kBar);
constexpr float kDim = 0.35f, kLift = 0.23f;

// Milliseconds from the start. The mark's are those of the logo's own animation, without its first empty frames.
constexpr double kSlideFrom = 600, kSlide = 420, kGrow = 560, kBeat = 490, kLiftFor = 380;
constexpr double kBeatsFrom = kSlideFrom + kSlide;

float share(double at, double from, double length) noexcept
{
    return static_cast<float>(std::clamp((at - from) / length, 0.0, 1.0));
}
float easeOut(float t) noexcept
{
    const float left = 1 - t;
    return 1 - left * left * left;
}

// An animation curve from 0,0 to 1,1 through two handles
struct Ease
{
    float x1, y1, x2, y2;
    float at(float x) const noexcept
    {
        const auto along = [](float t, float a, float b)
        { return 3 * (1 - t) * (1 - t) * t * a + 3 * (1 - t) * t * t * b + t * t * t; };
        float low = 0, high = 1;
        for (int i = 0; i < 16; ++i)
        {
            const float t = 0.5f * (low + high);
            (along(t, x1, x2) < x ? low : high) = t;
        }
        return std::min(along(low, y1, y2), 1.0f);
    }
};
constexpr Ease kRightEase{0.603f, 0.069f, 0.41f, 0.812f}, kLeftEase{0.285f, 0.35f, 0.303f, 1.054f};

std::uint32_t faded(std::uint32_t argb, float alpha) noexcept
{
    return (argb & 0x00FFFFFFu) | static_cast<std::uint32_t>(std::lround(255 * std::clamp(alpha, 0.0f, 1.0f))) << 24;
}

// Its left edge at `x`, standing on the baseline
void mark(DrawList& dl, std::uint32_t ink, float x, double ms)
{
    const float y = kBaseline - 0.5f * kMarkTall;
    // The right ring from its top, then the left one from where they meet
    dl.arc(x + kRightRing, y, kRing, kThick, 90, kQuarterOpen * kRightEase.at(share(ms, 0, 780)), ink);
    dl.arc(x + kLeftRing, y, kRing, kThick, 0, -kQuarterOpen * kLeftEase.at(share(ms, 350, 566)), ink);
    // The dot fills from its edge in
    const float full = share(ms, 480, 167), thick = kDot * full * full;
    dl.arc(x + kDotAt, kBaseline - kDot, kDot - 0.5f * thick, thick, 0, 360, ink);
}

void waves(DrawList& dl, std::uint32_t ink, float left, float width, double ms)
{
    const float grow = easeOut(share(ms, kSlideFrom, kGrow));
    if (grow <= 0)
        return;
    const double beats = (ms - kBeatsFrom) / kBeat, whole = std::floor(beats);
    const int lit = beats < 0 ? -1 : static_cast<int>(std::fmod(whole, kBeats));
    const float since = static_cast<float>(beats - whole);
    const float step = kBlock + (width - kBeats * kBlock) / (kBeats - 1);
    for (int b = 0; b < kBeats; ++b)
    {
        const float up = std::min(since * static_cast<float>(kBeat / kLiftFor), 1.0f);
        const float lift = b == lit ? std::sin(std::numbers::pi_v<float> * up) : 0.0f;
        const float light = b == lit ? std::max(lift, 1 - since) : 0.0f;
        const auto colour = faded(ink, grow * (kDim + (1 - kDim) * light));
        const float x = std::round(left + static_cast<float>(b) * step);
        for (int k = 0; k < kBars; ++k)
        {
            // A hit that dies away, rough like a drum's
            const auto at = static_cast<float>(k);
            const float rough = std::sin(at * 7.6f + static_cast<float>(b));
            const float tall = 1.2f * (1 + std::exp(-at / 10) * (12 + 11 * rough * rough));
            const float half = std::max(1.0f, std::round(tall * (1 + kLift * lift) * grow));
            dl.fill({x + at * kBarStep, kWaveMiddle - half, kBar, 2 * half}, colour);
        }
    }
}
} // namespace

void build(DrawList& dl, const theme::tk::Palette& colours, const TextMeasure& measure, double sinceMs)
{
    constexpr const char* kName = "Rephrase";
    dl.fill({0, 0, kCanvasWidth, tokens::canvasHeight}, colours.bg);
    const float width = kMarkWidth + kNameGap + std::round(measure(TextStyleId::Display, kName));
    const float left = std::round(0.5f * (kCanvasWidth - width)), alone = 0.5f * (kCanvasWidth - kMarkWidth);
    const float out = easeOut(share(sinceMs, kSlideFrom, kSlide));
    const float x = std::round(alone + (left - alone) * out);
    if (out > 0)
    {
        dl.text(left + kMarkWidth + kNameGap - (1 - out) * kNameSlide, kBaseline - kNameMiddle, Align::Left,
                TextStyleId::Display, faded(colours.text, out), kName);
        // Nothing of it shows left of the mark's right edge
        dl.fill({0, kBaseline - 100, x + kMarkWidth + kNameGap, 140}, colours.bg);
    }
    mark(dl, colours.text, x, sinceMs);
    waves(dl, colours.accent, left, width, sinceMs);
}
} // namespace gui::start
