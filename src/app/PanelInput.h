// The panel's events for one frame, and what to do when the panel lost some.
#pragma once

#include "hal/Input.h"

namespace app
{
// Passes each queued event to dispatch in order. lost(count) drops what a lost release would leave held: the modifiers
// and holds. Once a loss shows, lost runs, and the presses left in the batch are dropped: a lost release or press may
// come before any of them, so none can be read as meant. Releases and turns still pass. If the loss shows only after
// the batch, lost runs then, for a press whose release was lost.
template <typename Dispatch, typename Lost>
void drainPanel(hal::Panel& panel, long& seenDropped, Dispatch&& dispatch, Lost&& lost)
{
    const auto fresh = [&]
    {
        const long n = panel.dropped(), count = n - seenDropped;
        seenDropped = n;
        return count;
    };
    bool compromised = false;
    for (hal::ControlEvent e; panel.pop(e);) // the pop makes any loss before the event visible
    {
        if (const long count = fresh(); count != 0)
        {
            compromised = true;
            lost(count);
        }
        if (! compromised || e.kind != hal::ControlEvent::Kind::Press)
            dispatch(e);
    }
    if (const long count = fresh(); count != 0)
        lost(count);
}
} // namespace app
