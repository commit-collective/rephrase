#include "app/ShownTakes.h"

#include <algorithm>
#include <cstddef>
#include <vector>

namespace app
{
namespace
{
using gui::home::TakeCell;

constexpr int kLeftOut = 3;

// Which takes go first when there are more than rows. kLeftOut: no row at all
int rank(const gui::home::TakesView& takes, int slot)
{
    const auto& c = takes.cells[static_cast<std::size_t>(slot)];
    if (c.state == TakeCell::State::Empty)
        return kLeftOut;
    const bool selected = slot == takes.selected;
    if (selected && takes.showSelected)
        return 0;
    const auto recording = [](TakeCell::State s)
    { return s == TakeCell::State::Recording || s == TakeCell::State::Armed; };
    if (recording(c.state) || recording(c.next)) // or recorded again
        return selected ? 0 : 1;
    const bool heard =
        (c.state == TakeCell::State::Playing && c.onMain) || c.startWait || c.launchBeats >= 0 || c.stacked;
    return ! heard ? kLeftOut : selected ? 0 : 2;
}
} // namespace

ShownTakes shownTakes(const gui::home::TakesView& takes, const PadPage& page)
{
    std::vector<int> pads;
    for (int pad = 0; pad < kPadsPerPage; ++pad)
        if (const int slot = page.slotOf(pad); slot >= 0 && rank(takes, slot) != kLeftOut)
            pads.push_back(pad);
    ShownTakes shown;
    if (pads.size() > shown.pads.size())
    {
        std::stable_sort(pads.begin(), pads.end(),
                         [&](int a, int b) { return rank(takes, page.slotOf(a)) < rank(takes, page.slotOf(b)); });
        shown.hidden = static_cast<int>(pads.size() - shown.pads.size());
        pads.resize(shown.pads.size());
        std::sort(pads.begin(), pads.end());
    }
    shown.count = static_cast<int>(pads.size());
    std::copy(pads.begin(), pads.end(), shown.pads.begin());
    return shown;
}
} // namespace app
