// Adapted from follow_loop() in runtime/prolink.c of djs1000-mods, Copyright (c) 2026 The djs1000-mods authors,
// MIT OR Apache-2.0, used here under the MIT licence (licenses/djs1000-mods-MIT.txt).
#include "link/LoopTracker.h"

namespace prolink
{
namespace
{
bool powerOfTwo(std::uint32_t n) noexcept { return n != 0 && (n & (n - 1)) == 0; }

// 5, 9, 17 or 33: a loop of 4, 8, 16 or 32 whose end is just after a beat.
bool powerOfTwoAndOne(std::uint32_t n) noexcept
{
    return n >= 5 && n <= LoopTracker::kLongest + 1 && powerOfTwo(n - 1);
}
} // namespace

void LoopTracker::beat(std::uint32_t beat) noexcept
{
    if (last_ == 0)
    {
        lo_ = hi_ = last_ = beat;
        return;
    }
    if (beat == last_)
        return;
    if (beat > last_)
    {
        if (length_ != 0 && beat > first_ + length_) // out of it, forward
        {
            length_ = 0;
            candLo_ = candHi_ = 0;
            lo_ = beat;
        }
        hi_ = beat;
    }
    else if (last_ - beat <= kLongest + 1) // back: round the loop
    {
        const std::uint32_t n = hi_ - beat + 1; // from the beat it lands on to the last it reached
        if (length_ != 0 && beat < first_)
            length_ = 0;
        if (n >= 4 && n <= kLongest && powerOfTwo(n))
        {
            first_ = beat;
            length_ = n;
        }
        else if (powerOfTwoAndOne(n) && length_ == n - 1 && first_ == beat)
        {
            // the same loop, its end just after a beat
        }
        else if (hi_ - lo_ <= kLongest && lo_ == candLo_ && hi_ == candHi_)
        {
            // two rounds the same: a loop, or a new one (shorter, from the same beat)
            std::uint32_t m = hi_ - lo_ + 1;
            if (powerOfTwoAndOne(m))
                --m;
            if (m <= kLongest)
            {
                first_ = lo_;
                length_ = m;
            }
        }
        candLo_ = beat;
        candHi_ = hi_;
        lo_ = hi_ = beat;
    }
    else // a jump: a seek, a cue
    {
        length_ = 0;
        candLo_ = candHi_ = 0;
        lo_ = hi_ = beat;
    }
    last_ = beat;
}
} // namespace prolink
