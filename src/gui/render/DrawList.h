// A frame's drawing commands in canvas coordinates (lpx on the 800 x 480 canvas, one lpx a pixel of the LCD). Screens
// and widgets only ever append to a DrawList; every Renderer backend (GLES2, the software rasteriser) consumes the same
// list, so backends are interchangeable and comparable. Ported from v1 ui/render/DrawList.h unchanged.
//
// Colours are 0xAARRGGBB with straight alpha (theme tokens). Text is UTF-8, positioned by its vertical centre line
// like the mockups' dominant-baseline="middle": the alphabetic baseline sits half the style's
// x-height below y. After reserve(), appending does not allocate.
//
// Damage (gui/render/Damage.h): a DrawList is always the whole frame; backends diff it against the previous frame and
// redraw only what changed. invalidate()/invalidateAll() add explicit damage on top (the shell forwards Widget::dirty
// rects, or forces a full redraw); clear() drops it with the commands.
#pragma once

#include "base/Utf8.h"

#include <algorithm>
#include <array>
#include <cassert>
#include <cstdint>
#include <span>
#include <string_view>
#include <vector>

namespace gui
{
struct RectF
{
    float x = 0, y = 0, w = 0, h = 0;
    float right() const noexcept { return x + w; }
    float bottom() const noexcept { return y + h; }
    bool operator==(const RectF&) const = default;
};

enum class Align : std::uint8_t
{
    Left,
    Centre,
    Right
};

// The token type styles (tokens.json font.style), in generated order.
enum class TextStyleId : std::uint8_t
{
    Caption,
    Label,
    Body,
    BodyStrong,
    Title,
    ValueS,
    Value,
    Heading,
    HeadingDigits, // digits, a point and a dash alone
    HeadingS,
    Display, // the app's name alone: it has no other letters
    Count
};

// Which side of its line a Wave takes: both, mirrored, or one of them
enum class WaveSide : std::uint8_t
{
    Both,
    Up,
    Down
};

// A column of a Wave: three colours over each other, each no taller than the one before
struct WaveBar
{
    std::array<std::uint8_t, 3> tall{};  // of 255, the wave's reach
    std::uint8_t alpha = 255;            // the whole column's
    std::array<std::uint32_t, 3> inks{}; // 0xRRGGBB
    bool operator==(const WaveBar&) const = default;
};

struct DrawCmd
{
    enum class Op : std::uint8_t
    {
        Fill,   // rounded rectangle, radius may be 0
        Stroke, // rounded rectangle outline of strokeWidth, centred on the rect edge
        Text,
        Curve, // a line of strokeWidth through points evenly spaced across the rect, its edges smooth
        Arc,   // a part of a ring strokeWidth thick, its edges smooth. radius: to its middle
        Wave   // a waveform of columns side by side, one lpx each, its edges smooth. radius: its reach
    };
    Op op = Op::Fill;
    Align align = Align::Left;
    TextStyleId style = TextStyleId::Body;
    RectF rect{}; // Text: x = anchor x, y = centre line
    float radius = 0, strokeWidth = 0;
    std::uint32_t argb = 0;
    std::uint32_t textOffset = 0, textLength = 0; // Curve: its points. Arc: where from, how far. Wave: its columns
    WaveSide side = WaveSide::Both;               // Wave
    bool operator==(const DrawCmd&) const = default;
};

class DrawList
{
public:
    void reserve(std::size_t commands, std::size_t textBytes)
    {
        cmds_.reserve(commands);
        text_.reserve(textBytes);
        curves_.reserve(textBytes);
        bars_.reserve(commands * 4);
        damage_.reserve(32);
    }
    void clear() noexcept
    {
        cmds_.clear();
        text_.clear();
        curves_.clear();
        bars_.clear();
        damage_.clear();
        damageAll_ = false;
    }

    // Explicit damage in canvas lpx, redrawn even when the commands there did not change.
    void invalidate(RectF r)
    {
        if (r.w > 0 && r.h > 0)
            damage_.push_back(r);
    }
    void invalidateAll() noexcept { damageAll_ = true; }
    std::span<const RectF> invalidated() const noexcept { return damage_; }
    bool invalidatedAll() const noexcept { return damageAll_; }

    void fill(RectF r, std::uint32_t argb, float radius = 0)
    {
        if ((argb >> 24) != 0)
            cmds_.push_back({DrawCmd::Op::Fill, Align::Left, TextStyleId::Body, r, radius, 0, argb, 0, 0});
    }
    void stroke(RectF r, std::uint32_t argb, float width, float radius = 0)
    {
        if ((argb >> 24) != 0)
            cmds_.push_back({DrawCmd::Op::Stroke, Align::Left, TextStyleId::Body, r, radius, width, argb, 0, 0});
    }
    void text(float x, float yCentre, Align align, TextStyleId style, std::uint32_t argb, std::string_view utf8)
    {
        const auto offset = static_cast<std::uint32_t>(text_.size());
        text_.insert(text_.end(), utf8.begin(), utf8.end());
        cmds_.push_back({DrawCmd::Op::Text,
                         align,
                         style,
                         {x, yCentre, 0, 0},
                         0,
                         0,
                         argb,
                         offset,
                         static_cast<std::uint32_t>(utf8.size())});
    }

    // A line from x on, through a height each `step`: at least two of them, top to bottom like every y.
    void curve(float x, float step, std::span<const float> ys, float width, std::uint32_t argb)
    {
        if ((argb >> 24) == 0 || ys.size() < 2)
            return;
        const auto [low, high] = std::minmax_element(ys.begin(), ys.end());
        const auto offset = static_cast<std::uint32_t>(curves_.size());
        curves_.insert(curves_.end(), ys.begin(), ys.end());
        cmds_.push_back({DrawCmd::Op::Curve,
                         Align::Left,
                         TextStyleId::Body,
                         {x, *low, step * static_cast<float>(ys.size() - 1), *high - *low},
                         0,
                         width,
                         argb,
                         offset,
                         static_cast<std::uint32_t>(ys.size())});
    }

    // A part of a ring around a point, `width` thick. In degrees, 0 to the right and 90 up: from `from`, `sweep` on,
    // the other way round when it is negative.
    void arc(float x, float y, float radius, float width, float from, float sweep, std::uint32_t argb)
    {
        if ((argb >> 24) == 0 || width <= 0 || sweep == 0)
            return;
        const auto offset = static_cast<std::uint32_t>(curves_.size());
        curves_.insert(curves_.end(), {from, sweep});
        cmds_.push_back({DrawCmd::Op::Arc,
                         Align::Left,
                         TextStyleId::Body,
                         {x - radius, y - radius, 2 * radius, 2 * radius},
                         radius,
                         width,
                         argb,
                         offset,
                         2});
    }

    // A waveform from x on, up to `reach` away from its line at `middle`. waveBar() adds its columns.
    void wave(float x, float middle, float reach, WaveSide side)
    {
        const float top = side == WaveSide::Down ? middle : middle - reach;
        cmds_.push_back({DrawCmd::Op::Wave,
                         Align::Left,
                         TextStyleId::Body,
                         {x, top, 0, side == WaveSide::Both ? 2 * reach : reach},
                         reach,
                         0,
                         0,
                         static_cast<std::uint32_t>(bars_.size()),
                         0,
                         side});
    }
    // The next column of the wave just added
    void waveBar(const WaveBar& bar)
    {
        assert(! cmds_.empty() && cmds_.back().op == DrawCmd::Op::Wave);
        bars_.push_back(bar);
        ++cmds_.back().textLength;
        cmds_.back().rect.w += 1;
    }

    // Whether both draw the same frame, whatever damage was added to them
    bool sameDrawing(const DrawList& o) const noexcept
    {
        return cmds_ == o.cmds_ && text_ == o.text_ && curves_ == o.curves_ && bars_ == o.bars_;
    }
    std::span<const DrawCmd> commands() const noexcept { return cmds_; }
    std::span<const float> curveOf(const DrawCmd& c) const noexcept
    {
        return {curves_.data() + c.textOffset, c.textLength};
    }
    std::span<const WaveBar> barsOf(const DrawCmd& c) const noexcept
    {
        return {bars_.data() + c.textOffset, c.textLength};
    }
    std::string_view textOf(const DrawCmd& c) const noexcept { return {text_.data() + c.textOffset, c.textLength}; }

private:
    std::vector<DrawCmd> cmds_;
    std::vector<char> text_;
    std::vector<float> curves_;
    std::vector<WaveBar> bars_;
    std::vector<RectF> damage_;
    bool damageAll_ = false;
};
} // namespace gui
