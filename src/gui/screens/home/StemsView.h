// The SCALE page: the 16 takes as they lie on the pads, each with a chip in the colour of every stem it plays, and the
// four stem types in a column at their left. With a type chosen the pads switch that stem. The types' names and colours
// are here once, for the screen and the pads' lamps.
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
// 0 to 255: a stem that is not heard (kGrooveLamp says why not less), and one that is on in the headphones alone
inline constexpr std::uint8_t kStemOffLamp = 28, kStemCueLamp = 95;

inline constexpr float kStemTypeW = 96;
inline constexpr Box kStemTypesBox{50, 118, kStemTypeW, kContentBottom - 118};
inline constexpr Box kStemPadsBox{50 + kStemTypeW + 10, 118, kScreenRight - 60 - kStemTypeW, kContentBottom - 118};
// The types beside the pads' rows, DRUMS at the top
inline Box stemTypeBox(int type) noexcept
{
    const Box row = bigPadBox(kStemPadsBox, 4 * (3 - type));
    return {kStemTypesBox.x, row.y, kStemTypesBox.w, row.h};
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
inline int stemPadAt(int x, int y) noexcept
{
    for (int pad = 0; pad < 16; ++pad)
        if (bigPadBox(kStemPadsBox, pad).holds(x, y))
            return pad;
    return -1;
}

void stemPage(DrawList& dl, const HomeView& view, const UiContext& ctx);
} // namespace gui::home
