// What view B and the SNAPSHOTS page both show of a snapshot: the map of its pads, its range and what it waits for.
#pragma once

#include "gui/render/DrawList.h"
#include "gui/screens/home/HomeView.h"
#include "gui/screens/home/PadDraw.h"

#include <algorithm>
#include <cmath>
#include <string>

namespace gui::home
{
// Its 16 pads as they would change what MAIN plays, pad 1 bottom left
inline void snapshotPads(DrawList& dl, const SnapshotsView::Cell& c, const tokens::Palette& p, float x, float y,
                         float dot, float pitch)
{
    for (int pad = 0; pad < 16; ++pad)
    {
        const auto bit = 1u << pad;
        const int column = pad % 4, row = 3 - pad / 4;
        const std::uint32_t colour = (c.stays & bit) != 0     ? p.on
                                     : (c.comesIn & bit) != 0 ? p.text
                                     : (c.goesOut & bit) != 0 ? withAlpha(p.danger, 0.6f)
                                                              : p.line;
        dl.fill({x + static_cast<float>(column) * pitch, y + static_cast<float>(row) * pitch, dot, dot}, colour);
    }
}

// The snapshots of a page of the step keys: 17-32
inline std::string snapshotRange(int page)
{
    const int first = page * SnapshotsView::kKeys + 1;
    return std::to_string(first) + "-" + std::to_string(first + SnapshotsView::kKeys - 1);
}

// The armed one's wait: IN 6 BEATS
inline std::string snapshotWait(const SnapshotsView& s)
{
    if (s.drops)
        return "DROPS IN";
    if (s.waitBeats < 0)
        return "ARMED";
    const int beats = std::max(static_cast<int>(std::ceil(s.waitBeats)), 1);
    return "IN " + std::to_string(beats) + (beats == 1 ? " BEAT" : " BEATS");
}
} // namespace gui::home
