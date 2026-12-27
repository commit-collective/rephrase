// What the takes play with MAIN's effect, on its way from the audio thread to a file (app/MixFile.h).
#pragma once

#include <array>
#include <cstdint>

namespace engine
{
struct MixBlock
{
    static constexpr int kFrames = 64;
    std::uint64_t first = 0; // the number of its first frame, to notice a lost block
    double beat = 0;         // the master's beat its first frame is heard on, a bar at each multiple of 4
    double perFrame = 0;     // beats in a frame
    std::int32_t frames = 0;
    std::array<float, 2 * kFrames> samples{}; // left and right in turn
};
} // namespace engine
