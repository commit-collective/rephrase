// The panel's events for one frame, and what to do when the panel lost some.
#pragma once

#include "hal/Input.h"

namespace app
{
// Passes each queued event to dispatch in order, then calls lost(count) when the panel dropped events since the
// last call. The check comes after the batch: the dropped events are newer than any in the queue, so any press just
// dispatched may have lost its release.
template <typename Dispatch, typename Lost>
void drainPanel(hal::Panel& panel, long& seenDropped, Dispatch&& dispatch, Lost&& lost)
{
    for (hal::ControlEvent e; panel.pop(e);)
        dispatch(e);
    if (const long n = panel.dropped(); n != seenDropped)
    {
        lost(n - seenDropped);
        seenDropped = n;
    }
}
} // namespace app
