// The frames of the pads' takes: two buffers a pad, one for the take it plays and one for a new take of it. Which one
// is free is read from the takes' snapshot each time, never kept from their events, so a late or lost event cannot
// hand out frames a take still plays, fades out from or records into. The engine refuses those all the same.
// Plain code for the UI thread, tested on the host (tests/takes_test.cpp).
#pragma once

#include "engine/Takes.h"

#include <array>
#include <cstddef>
#include <new>
#include <vector>

namespace app
{
class TakeBuffers
{
public:
    // Frames for a new take of the pad, `floats` long, made and zeroed the first time they are needed so every page
    // is mapped. nullptr when both are in use or no memory is left.
    float* free(int slot, const engine::TakeInfo& take, std::size_t floats)
    {
        for (auto& b : pad(slot))
        {
            if (! b.empty() && (b.data() == take.buffer || b.data() == take.nextBuffer))
                continue;
            if (b.empty())
            {
                try
                {
                    b.assign(floats, 0.0f);
                    ++made_;
                }
                catch (const std::bad_alloc&)
                {
                    return nullptr;
                }
            }
            return b.size() >= floats ? b.data() : nullptr;
        }
        return nullptr;
    }

    // How many buffers have been made so far: a claim that raised it took the time to zero one.
    int made() const noexcept { return made_; }

private:
    std::array<std::vector<float>, 2>& pad(int slot) noexcept
    {
        return frames_[static_cast<std::size_t>(slot) % frames_.size()];
    }
    std::array<std::array<std::vector<float>, 2>, engine::kTakes> frames_;
    int made_ = 0;
};
} // namespace app
