#include "engine/BeatGrid.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace engine
{
namespace
{
std::int64_t mod(std::int64_t a, std::int64_t m) noexcept
{
    const auto r = a % m;
    return r < 0 ? r + m : r;
}

bool loopOfTakeLength(std::uint32_t beats) noexcept
{
    return beats == 2 || beats == 4 || beats == 8 || beats == 16 || beats == 32;
}

bool startsTake(const Grid& g, const Beat& b, int gridBeats) noexcept
{
    if (! g.loopAt || ! loopOfTakeLength(g.loopBeats))
        return startsTake(b, gridBeats, g.loopBeats, g.loopFirst);
    const auto away = std::llround((b.frame - *g.loopAt) / g.framesPerBeat); // its IN is on a beat, a little off here
    return mod(away, g.loopBeats) == 0 && (away >= 0 || ! g.loopWaits);
}

// The beat nearest to `frame` that has this place in the bar, counted from the anchor
std::int64_t beatNear(const Grid& g, double frame, int barBeat) noexcept
{
    const auto nearest = std::llround((frame - g.anchor.frame) / g.framesPerBeat);
    const auto away = mod(barBeat - g.beatAt(nearest).barBeat, 4); // 3 beats on is 1 back
    if (barBeat < 1 || away == 0)
        return nearest;
    const bool onward = away < 2 || (away == 2 && g.beatAt(nearest).frame < frame);
    return nearest + (onward ? away : away - 4);
}
} // namespace

Beat Grid::beatAt(std::int64_t k) const noexcept
{
    Beat b;
    b.frame = anchor.frame + static_cast<double>(k) * framesPerBeat;
    b.barBeat = static_cast<int>(mod(anchor.barBeat - 1 + k, 4)) + 1;
    if (anchor.trackBeat == 0)
        return b;
    const auto at = static_cast<std::int64_t>(anchor.trackBeat);
    const auto first = static_cast<std::int64_t>(loopFirst), length = static_cast<std::int64_t>(loopBeats);
    if (length > 0 && first > 0 && at >= first && at < first + length)
        b.trackBeat = static_cast<std::uint32_t>(first + mod(at - first + k, length));
    else if (at + k >= 1)
        b.trackBeat = static_cast<std::uint32_t>(at + k);
    return b;
}

double framesPerBeat(double bpm, double rate) noexcept
{
    return bpm > 0 ? rate * 60.0 / bpm : 0.0;
}

int takeBeats(std::uint32_t loopBeats, int chosenBeats) noexcept
{
    return loopOfTakeLength(loopBeats) ? static_cast<int>(loopBeats) : chosenBeats;
}

bool startsTake(const Beat& b, int gridBeats, std::uint32_t loopBeats, std::uint32_t loopFirst) noexcept
{
    if (loopOfTakeLength(loopBeats) && loopFirst != 0 && b.trackBeat != 0)
        return b.trackBeat == loopFirst;
    if (b.barBeat < 1)
        return false;
    if (gridBeats <= 4)
        return (b.barBeat - 1) % std::max(gridBeats, 1) == 0;
    if (b.barBeat != 1)
        return false;
    if (b.trackBeat < static_cast<std::uint32_t>(b.barBeat))
        return true; // the bar in the track is not known: every bar
    const std::uint32_t bar = (b.trackBeat - static_cast<std::uint32_t>(b.barBeat)) / 4;
    return bar % static_cast<std::uint32_t>(gridBeats / 4) == 0;
}

std::optional<Beat> nextStart(const Grid& g, double frame, int gridBeats) noexcept
{
    if (! g.valid || g.framesPerBeat <= 0)
        return std::nullopt;
    const auto k0 = static_cast<std::int64_t>(std::ceil((frame - g.anchor.frame) / g.framesPerBeat - 1e-6));
    for (std::int64_t k = k0; k < k0 + 64; ++k)
        if (const Beat b = g.beatAt(k); startsTake(g, b, gridBeats))
            return b;
    return std::nullopt;
}

std::optional<Beat> lastStart(const Grid& g, double frame, int gridBeats) noexcept
{
    if (! g.valid || g.framesPerBeat <= 0)
        return std::nullopt;
    const auto k0 = static_cast<std::int64_t>(std::floor((frame - g.anchor.frame) / g.framesPerBeat + 1e-6));
    for (std::int64_t k = k0; k > k0 - 64; --k)
        if (const Beat b = g.beatAt(k); startsTake(g, b, gridBeats))
            return b;
    return std::nullopt;
}

std::optional<RetroBeats> retroBeats(const Grid& g, double frame, int gridBeats, int beats,
                                     const std::optional<RetroEnd>& end) noexcept
{
    RetroBeats r;
    std::int64_t last = 0;
    if (end)
    {
        if (! g.valid || g.framesPerBeat <= 0)
            return std::nullopt;
        last = beatNear(g, end->frame, end->barBeat);
        r.endFrame = end->frame;
    }
    else
    {
        const auto at = lastStart(g, frame, gridBeats);
        if (! at)
            return std::nullopt;
        last = std::llround((at->frame - g.anchor.frame) / g.framesPerBeat);
        r.endFrame = at->frame;
    }
    r.first = last - beats;
    r.start = g.beatAt(r.first);
    r.start.frame = r.endFrame - beats * g.framesPerBeat;
    return r;
}

int takeBeatOf(const Beat& deck, const Beat& start, int beats, double nearBeat) noexcept
{
    if (beats <= 0)
        return 0;
    if (deck.trackBeat != 0 && start.trackBeat != 0)
        return static_cast<int>(mod(static_cast<std::int64_t>(deck.trackBeat) - start.trackBeat, beats));
    const int cycle = std::min(4, beats);
    int best = 0;
    double bestDistance = 1e9;
    for (int k = 0; k < beats; ++k)
    {
        if (mod(start.barBeat - 1 + k - (deck.barBeat - 1), cycle) != 0)
            continue;
        double d = std::fabs(k - nearBeat);
        d = std::min(d, beats - d);
        if (d < bestDistance)
        {
            bestDistance = d;
            best = k;
        }
    }
    return best;
}
} // namespace engine
