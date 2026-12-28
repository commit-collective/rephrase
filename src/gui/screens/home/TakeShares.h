// Where a take's audio plays, in shares of the whole take: what the clips, the pads and the slices are drawn from.
#pragma once

#include "gui/screens/home/HomeView.h"

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace gui::home
{
inline float wrapShare(float x) noexcept
{
    x -= static_cast<float>(static_cast<std::int32_t>(x)); // what std::fmod(x, 1) gives, without the call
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
// What a slice plays `into` it: slices start on the markers and read at the take's own speed, so at a slower tempo one
// ends early and its gap is filled, as the engine does (engine::TakeReader). `into` and `length` are in one unit.
struct SliceSound
{
    float at = 0;        // the place in the slice that plays
    bool filled = false; // in the gap
    bool silent = false;
};
inline SliceSound sliceSound(float into, float length, float speed, TakeCell::SliceGap gap) noexcept
{
    if (speed <= 0 || length <= 0)
        return {into};
    const float at = into / speed;
    if (at < length)
        return {at};
    if (gap == TakeCell::SliceGap::Silence)
        return {length, true, true};
    if (gap == TakeCell::SliceGap::Loop)
        return {std::fmod(at, length), true};
    const float turn = std::fmod(at, 2 * length); // forward, then backward
    return {turn < length ? turn : 2 * length - turn, true};
}
// Whether its slices end early and something fills them
inline bool fillsGaps(const TakeCell& c) noexcept
{
    return c.sliced && c.speed < 1 && c.sliceGap != TakeCell::SliceGap::Silence;
}
} // namespace gui::home
