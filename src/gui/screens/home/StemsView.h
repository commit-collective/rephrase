// The SCALE page: a row for each of the four stem types, with the takes MAIN hears it from, and the 16 pads in small,
// each with a bar for every stem its take plays, in the rows' order. With a type chosen the pads take the rows' place
// and switch that stem. The types' names and colours are here once, for the screen and the pads' lamps.
#pragma once

#include "gui/core/Widget.h"
#include "gui/render/DrawList.h"
#include "gui/screens/home/HomeLayout.h"
#include "gui/screens/home/HomeView.h"

#include <array>
#include <cstdint>

namespace gui::home
{
struct StemLook
{
    const char* name;
    std::uint32_t rgb;
};
inline constexpr std::array<StemLook, kStemTypes> kStemLook{{
    {"DRUMS", 0xFFA020},
    {"BASS", 0xFF3060},
    {"VOCALS", 0x40E060},
    {"OTHER", 0x20C8FF},
}};
// 0 to 255: a stem that is not heard (kGrooveLamp says why not less)
inline constexpr std::uint8_t kStemOffLamp = 28;

// The pads, in small beside the rows, and across the page once a type is chosen
inline constexpr float kStemTypeW = 104, kStemRowX = kScreenLeft + kStemTypeW + 4;
inline constexpr Box kStemMapBox{530, kSlimTop, kScreenRight - 530, kContentBottom - kSlimTop};
inline constexpr Box kStemPadsBox{kStemRowX + 2, kSlimTop, kScreenRight - kStemRowX - 2, kContentBottom - kSlimTop};
inline Box stemPadBox(int chosenType, int pad) noexcept
{
    return bigPadBox(chosenType < 0 ? kStemMapBox : kStemPadsBox, pad);
}
// The types beside the pads' rows, DRUMS at the top
inline Box stemTypeBox(int type) noexcept
{
    const Box row = bigPadBox(kStemPadsBox, 4 * (3 - type));
    return {kScreenLeft, row.y, kStemTypeW, row.h};
}
// Where the stem is heard from
inline Box stemRowBox(int type) noexcept
{
    const Box b = stemTypeBox(type);
    return {kStemRowX, b.y, kStemMapBox.x - 8 - kStemRowX, b.h};
}
// The type at a point, -1 for none
inline int stemTypeAt(int x, int y) noexcept
{
    for (int type = 0; type < kStemTypes; ++type)
        if (stemTypeBox(type).holds(x, y))
            return type;
    return -1;
}
// The pad at a point, -1 for none
inline int stemPadAt(int chosenType, int x, int y) noexcept
{
    for (int pad = 0; pad < 16; ++pad)
        if (stemPadBox(chosenType, pad).holds(x, y))
            return pad;
    return -1;
}

void stemPage(DrawList& dl, const HomeView& view, const UiContext& ctx);

// The names of the stems the selected take plays, on its waveform left of `right`, when it does not play all of them in
// full
void heardStemLabels(DrawList& dl, const HomeView& view, const UiContext& ctx, float right, float top);
} // namespace gui::home
