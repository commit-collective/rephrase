// View D: the 16 beats MAIN goes round in, over the whole width. Its waveform with the loop on it, over a key for each
// beat's pad. The colours are here once, for the screen and the pads' lamps.
#pragma once

#include "gui/core/Widget.h"
#include "gui/render/DrawList.h"
#include "gui/screens/home/HomeLayout.h"
#include "gui/screens/home/HomeView.h"

#include <cstdint>

namespace gui::home
{
inline constexpr std::uint32_t kLoopRgb = 0xFFA020;
// A take's playhead: in the loop's colour, and paler, while MAIN plays its loop instead of the takes
std::uint32_t takeHeadInk(const HomeView& view, const ::gui::tokens::Palette& p);
// A deck's loop, wherever the deck is named: LOOP and its beats, 0 when they are not known, on the loop's orange
float deckLoopTagWidth(const UiContext& ctx, std::uint32_t beats);
void deckLoopTag(DrawList& dl, const UiContext& ctx, float left, float middle, std::uint32_t beats);
// The same in two lines, for a deck's tile
void deckLoopStack(DrawList& dl, const UiContext& ctx, float right, float middle, std::uint32_t beats);
// 0 to 255: a pad that would do nothing now (kGrooveLamp says why not less)
inline constexpr std::uint8_t kLoopOffLamp = 28;

inline constexpr float kLoopBeatW = (kScreenRight - kScreenLeft) / kLoopCells, kLoopKeyGap = 4;
inline constexpr Box kLoopWaveBox{kScreenLeft, 100, kScreenRight - kScreenLeft, 240};
// EXIT LOOP, at the right of the title, while a loop is on. It flashes on the beat until its bar lets go
inline constexpr Box kLoopExitBox{640, 55, 150, 36};
inline constexpr Box loopBox(int pad) noexcept
{
    return {kLoopWaveBox.x + static_cast<float>(pad) * kLoopBeatW + kLoopKeyGap / 2, 350, kLoopBeatW - kLoopKeyGap, 60};
}
// The beat at a point, on its key or on the waveform over it, -1 for none
inline int loopPadAt(int x, int y) noexcept
{
    for (int pad = 0; pad < kLoopCells; ++pad)
    {
        const Box key = loopBox(pad);
        const float left = key.x - kLoopKeyGap / 2;
        if (key.holds(x, y) || Box{left, kLoopWaveBox.y, kLoopBeatW, kLoopWaveBox.h}.holds(x, y))
            return pad;
    }
    return -1;
}

void loopView(DrawList& dl, const HomeView& view, const UiContext& ctx);
} // namespace gui::home
