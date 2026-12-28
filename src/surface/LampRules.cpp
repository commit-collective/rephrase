// Lamp rules (ported from v1 io/controllers/LampRules.cpp). See LampRules.h.
#include "surface/LampRules.h"

#include "hal/Input.h"

#include <algorithm>
#include <cmath>

namespace surface
{
namespace
{
using hal::Control;

constexpr int brightnessScale(LampBrightness b) noexcept // out of 255
{
    switch (b)
    {
    case LampBrightness::Normal:
        return 255;
    case LampBrightness::Dimmed1:
        return 128;
    case LampBrightness::Dimmed2:
        return 84;
    case LampBrightness::Dimmed3:
        return 64;
    }
    return 255;
}

std::uint32_t blend(std::uint32_t from, std::uint32_t to, double t) noexcept // t 0 = from, 1 = to
{
    std::uint32_t out = 0;
    for (int shift = 0; shift <= 16; shift += 8) // lint-ok: the RGB byte shifts
    {
        const double a = (from >> shift) & 0xFF, b = (to >> shift) & 0xFF;
        out |= static_cast<std::uint32_t>(std::lround(a + (b - a) * t)) << shift;
    }
    return out;
}

bool blinkOn(double nowMs, double sinceMs, double hz) noexcept
{
    const double periodMs = 1000.0 / hz;
    return std::fmod(std::max(0.0, nowMs - sinceMs), periodMs) < periodMs * 0.5;
}

double pulse(double nowMs) noexcept // 0 … 1 … 0 over kPulseMs, the same phase for every lamp
{
    constexpr double kTwoPi = 6.283185307179586;
    return 0.5 - 0.5 * std::cos(kTwoPi * std::fmod(std::max(0.0, nowMs), kPulseMs) / kPulseMs);
}

int dimLevel(std::uint32_t rgb) noexcept
{
    return rgb == lampcolour::white ? kDimWhiteLevel : kDimLevel;
}

int steadyLevel(const LampState& s, double nowMs) noexcept // every state but Flash, unscaled
{
    switch (s.mode)
    {
    case LampMode::Off:
        return 0;
    case LampMode::On:
        return 255;
    case LampMode::Dim:
        return dimLevel(s.rgb);
    case LampMode::Faint:
        return kFaintLevel;
    case LampMode::Level:
        return s.level;
    case LampMode::Pulse:
        return static_cast<int>(std::lround(s.level + (255 - s.level) * pulse(nowMs)));
    case LampMode::BlinkSlow:
        return blinkOn(nowMs, s.sinceMs, kBlinkSlowHz) ? 255 : 0;
    case LampMode::BlinkFast:
        return blinkOn(nowMs, s.sinceMs, kBlinkFastHz) ? 255 : 0;
    case LampMode::Flash:
        break;
    }
    return 255;
}

} // namespace

LampOutput resolve(const LampState& s, double nowMs, LampBrightness b) noexcept
{
    int level = 0;
    std::uint32_t rgb = s.rgb;
    LampMode shape = s.mode; // Faint keeps at least 1 under the brightness preference
    if (s.mode == LampMode::Flash)
    {
        // Full white at the hit, eased back to the settle state: (1 − t)⁴ of the hit's light is left.
        const double t = std::clamp((nowMs - s.sinceMs) / kFlashMs, 0.0, 1.0);
        const double e = (1.0 - t) * (1.0 - t) * (1.0 - t) * (1.0 - t);
        const LampState base{s.settle == LampMode::Flash ? LampMode::On : s.settle, s.rgb, s.sinceMs, s.level};
        const int settled = s.rgb == 0 ? 0 : steadyLevel(base, nowMs);
        rgb = blend(s.rgb, lampcolour::white, e);
        level = static_cast<int>(std::lround(settled + (255 - settled) * e));
        shape = e > 0.0 ? LampMode::On : base.mode;
    }
    else
        level = steadyLevel(s, nowMs);
    if (level == 0 && s.offRgb != 0 && (s.mode == LampMode::BlinkSlow || s.mode == LampMode::BlinkFast))
    {
        rgb = s.offRgb;
        level = dimLevel(rgb);
    }
    if (rgb == 0)
        level = 0;
    level = shape == LampMode::Faint && level > 0 ? std::max(1, level * brightnessScale(b) / 255)
                                                  : level * brightnessScale(b) / 255;
    return {level == 0 ? 0u : rgb, static_cast<std::uint8_t>(level)};
}

void apply(const LampFrame& frame, double nowMs, LampBrightness b, hal::Panel& panel)
{
    for (std::size_t i = 0; i < hal::kControlCount; ++i)
    {
        const auto c = static_cast<Control>(i);
        const auto kind = hal::info(c).lamp;
        if (kind == hal::LampKind::None)
            continue;
        // The panel dims the mono lamps by its own step, and leaves the colours to the levels sent
        const auto out = resolve(frame.lamps[i], nowMs, kind == hal::LampKind::Rgb ? b : LampBrightness::Normal);
        panel.setLamp(c,
                      hal::Rgb{static_cast<std::uint8_t>(out.rgb >> 16), static_cast<std::uint8_t>(out.rgb >> 8),
                               static_cast<std::uint8_t>(out.rgb)},
                      out.level);
    }
    panel.setBrightness(static_cast<std::uint8_t>(hal::kPanelBrightnessFull - static_cast<int>(b)));
    panel.commitLamps();
}
} // namespace surface
