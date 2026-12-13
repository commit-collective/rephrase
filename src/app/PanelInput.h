// The panel's events for one frame, and what to do when the panel lost some.
#pragma once

#include "hal/Input.h"

namespace app
{
// Passes each queued event to dispatch in order. lost(count) drops what a lost release would leave held: the modifiers
// and holds. A press dispatched before the loss shows may have lost its release, and an event the panel queued after
// the loss may follow a lost release. So once the loss shows, lost runs before the next event and after each event to
// the end of the batch (count 0 when nothing more was lost), and once more if the loss shows only after the batch.
template <typename Dispatch, typename Lost>
void drainPanel(hal::Panel& panel, long& seenDropped, Dispatch&& dispatch, Lost&& lost)
{
    const auto fresh = [&] {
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
        dispatch(e);
        if (compromised)
            lost(0);
    }
    if (const long count = fresh(); count != 0)
        lost(count);
}
} // namespace app
