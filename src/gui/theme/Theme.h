// The active theme: the generated token constants (tools/gen/gen_theme.py from resources/design/tokens.json) and a
// few colour helpers. Screens use token names only, so no colour, size or duration is written in a screen. Dark is
// the default palette. The light one is generated from the same file.
#pragma once

#include "gui/ThemeTokens.h"
#include "gui/render/DrawList.h"

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace gui::theme
{
namespace tk = ::gui::tokens;

inline const tk::Palette& palette(bool dark = true) noexcept
{
    return dark ? tk::dark : tk::light;
}

inline const tk::TextStyle& textStyle(TextStyleId id) noexcept
{
    static constexpr const tk::TextStyle* styles[] = {&tk::caption, &tk::label,  &tk::body,  &tk::bodyStrong,
                                                      &tk::title,   &tk::valueS, &tk::value, &tk::valueL,
                                                      &tk::display, &tk::heading};
    return *styles[static_cast<int>(id)];
}

// A colour with its alpha multiplied by `opacity` (0..1).
inline std::uint32_t withOpacity(std::uint32_t argb, float opacity) noexcept
{
    const auto a =
        static_cast<std::uint32_t>(std::lround(static_cast<float>(argb >> 24) * std::clamp(opacity, 0.0f, 1.0f)));
    return (a << 24) | (argb & 0x00FFFFFFu);
}

// 50 % duty blink of the given period (motion.blink-slow or blink-fast): true in the "on" half.
inline bool blinkOn(double nowMs, int periodMs) noexcept
{
    if (periodMs <= 0)
        return true;
    const auto phase = static_cast<long long>(nowMs < 0 ? 0 : nowMs) % periodMs;
    return phase < periodMs / 2;
}
} // namespace gui::theme
