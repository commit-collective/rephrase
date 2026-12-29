// What the pads on the screen share, whatever their size and page: the colours of their state, the mark of the
// headphones and their take's name.
#pragma once

#include "gui/core/Control.h"
#include "gui/core/FitText.h"
#include "gui/core/Widget.h"
#include "gui/render/DrawList.h"
#include "gui/screens/home/HomeView.h"
#include "gui/theme/Theme.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace gui::home
{
inline std::uint32_t withAlpha(std::uint32_t c, float a)
{
    return ::gui::theme::withOpacity(c, a);
}
// A lamp's colour (RGB) on the screen
inline std::uint32_t opaque(std::uint32_t rgb, float opacity = 1) noexcept
{
    return ::gui::theme::withOpacity(0xFF000000u | rgb, opacity);
}

// The selected take is white, on the pads as on the screen. Violet is for the app's own controls.
// The frame of what is selected or in use among boxes, in the place of the box's own
inline void selectedMark(DrawList& dl, const RectF& r, const ::gui::tokens::Palette& p)
{
    controlOver(dl, r, p.text, 4);
}
// Which take it is, where it has no pad: dark on white for the selected one
inline void takeTag(DrawList& dl, const UiContext& ctx, float x, float y, Align align, std::string_view take,
                    bool selected, std::uint32_t ink)
{
    if (selected)
    {
        constexpr float kPad = 3, kHigh = 16;
        const float w = ctx.measure(TextStyleId::Label, take);
        dl.fill({std::round(align == Align::Right ? x - w : x) - kPad, y - kHigh / 2, std::round(w) + 2 * kPad, kHigh},
                ctx.palette.text);
    }
    dl.text(x, y, align, TextStyleId::Label, selected ? ctx.palette.bg : ink, take);
}

// The browse knob's cursor: white corners a little past the box's own, so that they show over the selected take's
// frame too
inline void browseMark(DrawList& dl, const RectF& r, const ::gui::tokens::Palette& p)
{
    constexpr float kLen = 12, kW = 4, kOut = 2;
    const float x0 = r.x - kOut, y0 = r.y - kOut, x1 = r.x + r.w + kOut, y1 = r.y + r.h + kOut;
    for (const float x : {x0, x1 - kLen})
    {
        dl.fill({x, y0, kLen, kW}, p.text);
        dl.fill({x, y1 - kW, kLen, kW}, p.text);
    }
    for (const float y : {y0, y1 - kLen})
    {
        dl.fill({x0, y, kW, kLen}, p.text);
        dl.fill({x1 - kW, y, kW, kLen}, p.text);
    }
}

// An outline drawn wholly inside `r`: a stroke grows out by half its width, so it goes in by as much
inline void insideStroke(DrawList& dl, const RectF& r, std::uint32_t argb, float width)
{
    const float side = width * 0.5f;
    dl.stroke({r.x + side, r.y + side, r.w - width, r.h - width}, argb, width);
}

// The look of a pad (PadLook): its fill, its frame and the colour of what is written on it. A flash shows the look it
// goes to, then the one it leaves.
struct PadColours
{
    std::uint32_t fill = 0, frame = 0, text = 0;
    float frameWidth = 1;
};
inline PadColours padColours(PadLook look, const UiContext& ctx, float fillAlpha)
{
    const auto& p = ctx.palette;
    const bool fast = ::gui::theme::blinkOn(ctx.nowMs, ::gui::tokens::motionBlinkFastMs);
    const bool slow = ::gui::theme::blinkOn(ctx.nowMs, ::gui::tokens::motionBlinkSlowMs);
    const auto hair = static_cast<float>(::gui::tokens::borderHairline),
               focus = static_cast<float>(::gui::tokens::borderFocus);
    const PadColours stopped{p.surface, p.muted, p.muted, hair},
        playing{withAlpha(p.on, fillAlpha), p.on, p.text, focus};
    switch (look)
    {
    case PadLook::Empty:
        return {0, p.line, p.muted, hair};
    case PadLook::Armed:
        return {0, slow ? p.danger : p.line, p.danger, focus};
    case PadLook::Recording:
        return {withAlpha(p.danger, fillAlpha), p.danger, p.text, focus};
    case PadLook::Stopped:
        return stopped;
    case PadLook::Starting:
        return fast ? playing : stopped;
    case PadLook::Playing:
        return playing;
    case PadLook::Stopping:
        return fast ? stopped : playing;
    case PadLook::Stacked:
        return slow ? playing : stopped;
    }
    return stopped;
}

// A take's name: large when asked and it fits, else smaller, then cut with an ellipsis. On the selected pad a
// name still too long scrolls instead, a letter at a time, with a pause at each end.
inline void padName(DrawList& dl, const UiContext& ctx, const std::string& name, float x, float y, float width,
                    bool scroll, std::uint32_t colour, bool large)
{
    if (width <= 0 || name.empty())
        return;
    if (large && ctx.measure(TextStyleId::Heading, name) <= width)
    {
        dl.text(x, y, Align::Left, TextStyleId::Heading, colour, name);
        return;
    }
    constexpr TextStyleId kSmall = TextStyleId::BodyStrong;
    if (! scroll || ctx.measure(kSmall, name) <= width)
    {
        dl.text(x, y, Align::Left, kSmall, colour, fittedName(ctx.measure, kSmall, name, width));
        return;
    }
    std::vector<std::size_t> starts; // where each code point starts
    for (std::size_t i = 0; i < name.size(); ++i)
        if ((static_cast<unsigned char>(name[i]) & 0xC0) != 0x80)
            starts.push_back(i);
    std::size_t last = 0; // the first start whose rest fits
    while (last + 1 < starts.size() && ctx.measure(kSmall, name.substr(starts[last])) > width)
        ++last;
    constexpr double kHoldMs = 1500, kStepMs = 180;
    const double t = std::fmod(std::max(ctx.nowMs, 0.0), 2 * kHoldMs + static_cast<double>(last) * kStepMs);
    const auto k = static_cast<std::size_t>(std::clamp((t - kHoldMs) / kStepMs, 0.0, static_cast<double>(last)));
    dl.text(x, y, Align::Left, kSmall, colour, fitted(ctx.measure, kSmall, name.substr(starts[k]), width, ""));
}
} // namespace gui::home
