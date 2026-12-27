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
#include <vector>

namespace gui::home
{
inline std::uint32_t withAlpha(std::uint32_t c, float a)
{
    return ::gui::theme::withOpacity(c, a);
}

// The browse knob's cursor: white corners flush with the box's own corners, apart from the selected take's frame
inline void browseMark(DrawList& dl, const RectF& r, const ::gui::tokens::Palette& p)
{
    constexpr float kLen = 9, kW = 2;
    const float x0 = r.x, y0 = r.y, x1 = r.x + r.w, y1 = r.y + r.h;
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

// A take on SLICE: three short bars after its number. Gives the width it takes.
inline float sliceMark(DrawList& dl, const TakeCell& c, float x, float middle, std::uint32_t colour)
{
    if (c.state != TakeCell::State::Playing || ! c.sliced)
        return 0;
    for (int i = 0; i < 3; ++i)
        dl.fill({std::round(x) + static_cast<float>(4 * i), std::round(middle) - 4, 2, 8}, colour);
    return 10;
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
