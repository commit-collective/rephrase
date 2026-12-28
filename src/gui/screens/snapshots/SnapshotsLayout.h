// Where the SNAPSHOTS page's ranges, cards and buttons stand: SnapshotsScreen draws them there, and a touch is looked
// up there.
#pragma once

#include "gui/screens/home/HomeLayout.h"

#include <cmath>
#include <cstdint>

namespace gui::snapshots
{
using home::Box;
using home::SnapshotsView;

// The buttons under the cards, for the snapshot in focus
enum class Key : std::uint8_t
{
    Arm,
    StoreOver,
    Delete,
    None,
};
inline constexpr int kKeys = 3;

inline constexpr float kRangeW = 97, kRangePitch = 101;
inline constexpr float kRangesLeft = home::kScreenRight - (SnapshotsView::kPages - 1) * kRangePitch - kRangeW;
inline constexpr Box rangeBox(int page) noexcept
{
    return {kRangesLeft + static_cast<float>(page) * kRangePitch, 55, kRangeW, 38};
}
inline Box cardBox(int key) noexcept // eight by two, as the step keys lie
{
    constexpr float kPitch = 97.75f;
    const int column = key % 8, row = key / 8;
    return {std::round(home::kScreenLeft + static_cast<float>(column) * kPitch), 99 + static_cast<float>(row) * 130, 94,
            126};
}
inline constexpr Box keyBox(Key key) noexcept
{
    return {home::kScreenLeft + static_cast<float>(key) * 262, 362, 256, 48};
}

inline int rangeAt(int x, int y) noexcept // -1 for none, as below
{
    for (int i = 0; i < SnapshotsView::kPages; ++i)
        if (rangeBox(i).holds(x, y))
            return i;
    return -1;
}
inline int cardAt(int x, int y) noexcept
{
    for (int i = 0; i < SnapshotsView::kKeys; ++i)
        if (cardBox(i).holds(x, y))
            return i;
    return -1;
}
inline Key keyAt(int x, int y) noexcept
{
    for (int i = 0; i < kKeys; ++i)
        if (keyBox(static_cast<Key>(i)).holds(x, y))
            return static_cast<Key>(i);
    return Key::None;
}
} // namespace gui::snapshots
