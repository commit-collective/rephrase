// A pad's take and its knobs as the app keeps them, for the undo history, the snapshots, the arrangement and the
// sessions. Plain data.
#pragma once

#include "app/AudioPool.h"
#include "app/TakeName.h"
#include "engine/Takes.h"

#include <array>
#include <cstdint>
#include <string>

namespace app
{
// A pad's take as the session keeps it: what brings it back as it was
struct PadTake
{
    AudioPool::Handle asset; // none: the pad is empty
    std::uint32_t id = 0;
    int cutBeats = 0;
    double cutFramesPerBeat = 0;
    engine::TakeControls controls{};
    int countBeats = 0; // the beats the knobs were set in, 0 for its cut beats
    std::string name;
    TakeSource source;
    bool empty() const noexcept { return ! asset.valid(); }
    bool operator==(const PadTake& o) const noexcept
    {
        return asset == o.asset && id == o.id && cutBeats == o.cutBeats && cutFramesPerBeat == o.cutFramesPerBeat &&
               controls == o.controls && countBeats == o.countBeats && name == o.name;
    }
};
using Session = std::array<PadTake, engine::kTakes>;
} // namespace app
