// What the UI reads of the takes each period: a snapshot of them, and their events. Plain code for the audio thread,
// tested on the host (tests/takes_test.cpp).
#pragma once

#include "base/rt/SpscQueue.h"
#include "base/rt/TripleBuffer.h"
#include "engine/Looper.h"
#include "engine/Takes.h"

#include <array>
#include <cstdint>

namespace engine
{
// CUE: MAIN goes on with its last sequence while what plays is only heard in PHONES (engine/Engine.h)
enum class CueState : std::uint8_t
{
    Off,
    Waits, // for the sequence to have played whole
    On,
    Leaves, // on the launch boundary
};
constexpr const char* cueName(CueState c) noexcept
{
    constexpr const char* kNames[] = {"off", "waits", "on", "leaves"};
    return kNames[static_cast<int>(c)];
}

struct TakesSnapshot
{
    std::array<TakeInfo, kTakes> takes{};
    float startBeats = -1; // the transport: beats until it plays, -1 when it does not wait to
    bool stopping = false; // STOP waits for its bar
    // What SHIFT + an empty pad would take now: from and to, in ms before now, or why it would be refused (-1: not)
    int retroWhy = 0;
    float retroFromAgoMs = 0, retroToAgoMs = 0;
    bool dropping = false;           // what STRIP HOLD let go waits for its launch boundary
    bool sounds = false;             // MAIN is heard, by the room or in PHONES: from the takes, its loop or CUE
    LoopState loop;                  // MAIN's
    bool loopLeaves = false;         // it is let go on the launch boundary
    float loopBeats = -1;            // until then, -1 when it does not wait to
    CueState cue = CueState::Off;    // CUE
    float cueBeats = -1;             // until it turns on or off, -1 when it does not wait to
    std::uint32_t applied = 0;       // the commands the engine has taken so far, to compare with Engine::sent()
    std::uint32_t switchCancels = 0; // the switches cancelled before their bar: one more is a cancel that was in time
    std::uint32_t lastId = 0;        // the last id a take was given: a restored take of a loaded session takes the next
};

using TakeEvents = base::rt::SpscQueue<TakeEvent, 64>;

// The takes' snapshot first, then their events: an event the UI reads always finds its take as it was then, or newer,
// in the snapshot. `more` fills the rest of the snapshot before it is published.
template <class Fill>
void publishTakes(TakeBank& bank, base::rt::TripleBuffer<TakesSnapshot>& snapshot, TakeEvents& events,
                  Fill&& more) noexcept
{
    auto& s = snapshot.write();
    for (int i = 0; i < kTakes; ++i)
        s.takes[static_cast<std::size_t>(i)] = bank.info(i);
    s.startBeats = bank.startBeats();
    s.stopping = bank.stopping();
    s.lastId = bank.lastId();
    more(s);
    snapshot.publish();
    for (TakeEvent e; bank.popEvent(e);)
        (void)events.push(e); // full only when the UI stalls
}
} // namespace engine
