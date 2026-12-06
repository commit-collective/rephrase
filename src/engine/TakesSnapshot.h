// What the UI reads of the takes each period: a snapshot of them, and their events. Plain code for the audio thread,
// tested on the host (tests/takes_test.cpp).
#pragma once

#include "base/rt/SpscQueue.h"
#include "base/rt/TripleBuffer.h"
#include "engine/Takes.h"

#include <array>

namespace engine
{
struct TakesSnapshot
{
    std::array<TakeInfo, kTakes> takes {};
    float startBeats = -1; // the transport: beats until it plays, -1 when it does not wait to
    // The project clock's tempo (engine/Scheduler.h): what the timeline scales by without the master
    float clockBpm = static_cast<float>(Scheduler::kStartBpm);
    // What SHIFT + an empty pad would take now: from and to, in ms before now, or why it would be refused (-1: not)
    int retroWhy = 0;
    float retroFromAgoMs = 0, retroToAgoMs = 0;
};

using TakeEvents = base::rt::SpscQueue<TakeEvent, 64>;

// The takes' snapshot first, then their events: an event the UI reads always finds its take as it was then, or newer,
// in the snapshot. `more` fills the rest of the snapshot before it is published.
template <class Fill>
void publishTakes(TakeBank& bank, base::rt::TripleBuffer<TakesSnapshot>& snapshot, TakeEvents& events, Fill&& more) noexcept
{
    auto& s = snapshot.write();
    for (int i = 0; i < kTakes; ++i)
        s.takes[static_cast<std::size_t>(i)] = bank.info(i);
    s.startBeats = bank.startBeats();
    s.clockBpm = static_cast<float>(bank.clockBpm());
    more(s);
    snapshot.publish();
    for (TakeEvent e; bank.popEvent(e);)
        (void) events.push(e); // full only when the UI stalls
}
} // namespace engine
