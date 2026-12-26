// The LOOP page: the 16 beats MAIN goes round in, in the timeline's place. Its waveform with the loop on it, over a
// cell for each beat's pad. The colours are here once, for the screen and the pads' lamps.
#pragma once

#include "gui/core/Widget.h"
#include "gui/render/DrawList.h"
#include "gui/screens/home/HomeLayout.h"
#include "gui/screens/home/HomeView.h"

#include <cstdint>

namespace gui::home
{
inline constexpr std::uint32_t kLoopBeatRgb = 0x20C8FF, kLoopRgb = 0xFFA020;
// 0 to 255: a pad that can be pressed and one that would do nothing now (kGrooveLamp says why not less), and MAIN's own
// place while a loop is heard
inline constexpr std::uint8_t kLoopReadyLamp = 60, kLoopOffLamp = 28, kLoopMainLamp = 110;

inline constexpr float kLoopHeadH = 36, kLoopCellH = 36, kLoopBeatW = kTimelineBox.w / kLoopCells;
inline constexpr Box kLoopWaveBox{kTimelineBox.x, kTimelineBox.y + kLoopHeadH, kTimelineBox.w,
                                  kTimelineBox.h - kLoopHeadH - kLoopCellH};
// EXIT LOOP, over the waveform, flush right, while a loop is on
inline constexpr float kLoopExitW = 104, kLoopExitH = 30;
inline constexpr Box kLoopExitBox{kTimelineBox.x + kTimelineBox.w - kLoopExitW, kTimelineBox.y, kLoopExitW, kLoopExitH};
inline constexpr Box loopBox(int pad) noexcept
{
    return {kTimelineBox.x + static_cast<float>(pad) * kLoopBeatW, kLoopWaveBox.y + kLoopWaveBox.h, kLoopBeatW,
            kLoopCellH};
}
// The beat at a point, on its cell or on the waveform over it, -1 for none
inline int loopPadAt(int x, int y) noexcept
{
    for (int pad = 0; pad < kLoopCells; ++pad)
    {
        const Box cell = loopBox(pad);
        if (cell.holds(x, y) || Box{cell.x, kLoopWaveBox.y, cell.w, kLoopWaveBox.h}.holds(x, y))
            return pad;
    }
    return -1;
}

void loopPage(DrawList& dl, const HomeView& view, const UiContext& ctx);
} // namespace gui::home
