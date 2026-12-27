// What a snapshot would change on MAIN, for its small map of the pads on the screen.
#pragma once

#include "app/History.h"
#include "engine/Takes.h"
#include "gui/screens/home/HomeView.h"

#include <cstddef>
#include <cstdint>
#include <span>

namespace app
{
// The pads the audience hears now, one bit each, whatever waits
inline std::uint32_t heardPads(std::span<const engine::TakeInfo> takes) noexcept
{
    std::uint32_t main = 0;
    for (std::size_t i = 0; i < takes.size(); ++i)
        if (const auto& t = takes[i]; t.state == engine::TakeState::Playing && ! t.clearing && t.onMain)
            main |= 1u << i;
    return main;
}

inline gui::home::SnapshotsView::Cell snapshotCell(const Snapshot& snapshot,
                                                   std::span<const engine::TakeInfo> takes) noexcept
{
    const std::uint32_t main = heardPads(takes);
    gui::home::SnapshotsView::Cell cell;
    cell.stored = true;
    for (std::size_t i = 0; i < takes.size(); ++i)
        if ((snapshot.main & main & 1u << i) != 0 && snapshot.pads[i].id == takes[i].id)
            cell.stays |= 1u << i;
    cell.comesIn = snapshot.main & ~cell.stays;
    cell.goesOut = main & ~snapshot.main;
    return cell;
}
} // namespace app
