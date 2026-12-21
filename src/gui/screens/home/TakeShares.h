// Where a take's audio plays, in shares of the whole take: what the clips, the pads and the slices are drawn from.
#pragma once

#include "gui/screens/home/HomeView.h"

#include <algorithm>
#include <cmath>

namespace gui::home
{
inline float wrapShare(float x) noexcept
{
    x = std::fmod(x, 1.0f);
    return x < 0 ? x + 1 : x;
}
// The part of a take its round plays, from its START, as long as LENGTH says
inline float roundShare(const TakeCell& c) noexcept
{
    return c.beats > 0 && c.roundBeats > 0 ? std::clamp(c.roundBeats / static_cast<float>(c.beats), 0.0f, 1.0f) : 1.0f;
}
// The place in the take that plays at `at`, a share of its round. POSITION moves the audio inside the round: what plays
// there is that much earlier in the take.
inline float playedShare(const TakeCell& c, float at) noexcept
{
    const float share = roundShare(c);
    return wrapShare(c.roundStart + wrapShare(wrapShare(at) - c.positionShare / share) * share);
}
} // namespace gui::home
