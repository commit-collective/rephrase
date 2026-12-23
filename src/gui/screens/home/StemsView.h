// The SCALE page: the stems of the takes on the selected take's row of pads, in the timeline's place. A column is a
// take, a row a stem, as on the pads. The rows' names and colours are here once, for the screen and the pads' lamps.
#pragma once

#include "gui/core/Widget.h"
#include "gui/render/DrawList.h"
#include "gui/screens/home/HomeLayout.h"
#include "gui/screens/home/HomeView.h"

#include <array>
#include <cstddef>
#include <cstdint>

namespace gui::home
{
struct StemRowLook
{
    const char* name;
    std::uint32_t rgb;
};
inline constexpr std::array<StemRowLook, kStemRows> kStemLook{{
    {"DRUMS", 0xFFA020},
    {"BASS", 0xFF3060},
    {"VOCALS", 0x40E060},
    {"OTHER", 0x20C8FF},
}};
// 0 to 255: a stem that is off (kGrooveLamp says why not less), and one that is on in a take that is not on MAIN
inline constexpr std::uint8_t kStemOffLamp = 28, kStemReadyLamp = 95;

// The page's parts are numbered as the pads, from the bottom left
inline constexpr int stemRow(int pad) noexcept
{
    return kStemRows - 1 - pad / kStemColumns;
}
inline constexpr float kStemHeadH = 44, kStemGap = 6;
inline constexpr Box stemHeadBox(int column) noexcept
{
    constexpr float w = (kTimelineBox.w - (kStemColumns - 1) * kStemGap) / kStemColumns;
    return {kTimelineBox.x + static_cast<float>(column) * (w + kStemGap), kTimelineBox.y, w, kStemHeadH};
}
inline constexpr Box stemBox(int pad) noexcept
{
    constexpr float h = (kTimelineBox.h - kStemHeadH - kStemRows * kStemGap) / kStemRows;
    const Box head = stemHeadBox(pad % kStemColumns);
    return {head.x, head.y + head.h + kStemGap + static_cast<float>(stemRow(pad)) * (h + kStemGap), head.w, h};
}
// The part at a point, -1 for none
inline int stemPadAt(int x, int y) noexcept
{
    for (int pad = 0; pad < kStemRows * kStemColumns; ++pad)
        if (stemBox(pad).holds(x, y))
            return pad;
    return -1;
}

void stemGrid(DrawList& dl, const HomeView& view, const UiContext& ctx);
} // namespace gui::home
