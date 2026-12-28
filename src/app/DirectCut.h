// A take read from a deck's track file instead of LINE IN: which stretches of the track hold the beats that LINE IN
// would bring. Plain code, tested on the host (tests/direct_cut_test.cpp).
#pragma once

#include "engine/BeatGrid.h"
#include "engine/Takes.h"
#include "link/Analysis.h"

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace app
{
struct DirectCut
{
    struct Stretch
    {
        double fromMs = 0, toMs = 0; // in the track
    };
    int beats = 0;
    // One after the other they make the take. More than one when the deck loops over fewer beats than the take has.
    std::vector<Stretch> stretches;

    double lengthMs() const noexcept
    {
        double ms = 0;
        for (const auto& s : stretches)
            ms += s.toMs - s.fromMs;
        return ms;
    }
    // Where stretch i starts in the take, in frames. The last one ends at startOf(stretches.size()).
    std::uint32_t startOf(std::size_t i, double rate) const noexcept
    {
        double ms = 0;
        for (std::size_t s = 0; s < i && s < stretches.size(); ++s)
            ms += stretches[s].toMs - stretches[s].fromMs;
        return static_cast<std::uint32_t>(std::lround(ms / 1000 * rate));
    }
};

// No stretch is shorter: a beat at 600 BPM. A damaged grid may say so, and the seam would not fit in it.
inline constexpr double kShortestMs = 100;

// When beat `beat` (from 1) is in the track, in ms. Past the grid's last beat it goes on at the last tempo.
inline double beatMs(std::span<const prolink::GridBeat> grid, std::uint32_t beat) noexcept
{
    const auto at = static_cast<std::size_t>(beat) - 1;
    if (at < grid.size())
        return grid[at].timeMs;
    const auto& last = grid.back();
    return last.timeMs + static_cast<double>(at - grid.size() + 1) * 60000.0 * 100 / last.bpm100;
}

// The take of these beats of the track, one after the other. None when one is not known, or the take is longer than
// `longestMs`.
inline std::optional<DirectCut> cutOf(std::span<const std::uint32_t> beats, std::span<const prolink::GridBeat> grid,
                                      double longestMs)
{
    if (grid.empty() || grid.back().bpm100 == 0 || beats.empty())
        return std::nullopt;
    DirectCut cut;
    cut.beats = static_cast<int>(beats.size());
    std::uint32_t last = 0;
    for (const auto beat : beats)
    {
        if (beat == 0)
            return std::nullopt;
        if (beat != last + 1 || cut.stretches.empty())
            cut.stretches.push_back({beatMs(grid, beat), 0});
        cut.stretches.back().toMs = beatMs(grid, beat + 1);
        last = beat;
    }
    for (const auto& s : cut.stretches)
        if (! (s.toMs - s.fromMs >= kShortestMs))
            return std::nullopt;
    return cut.lengthMs() <= longestMs ? std::optional(std::move(cut)) : std::nullopt;
}

// The take a pad hit at `now` would record from the deck of `deck`, whose frames and `now` are in the same unit, and
// whose loop is `loopBeats` from `loopFirst` when the take does not start with it. A `retro` one is the `beats` that
// ended on the last boundary. None when the deck's place in its track is not known.
inline std::optional<DirectCut> directCut(const engine::Grid& deck, double now, int gridBeats, int beats, bool retro,
                                          std::span<const prolink::GridBeat> grid, double longestMs,
                                          std::uint32_t loopBeats = 0, std::uint32_t loopFirst = 0)
{
    if (beats <= 0)
        return std::nullopt;
    std::int64_t first = 0;
    if (retro)
    {
        const auto past = engine::retroBeats(deck, now, gridBeats, beats);
        if (! past)
            return std::nullopt;
        first = past->first;
    }
    else
    {
        const auto start = engine::nextStart(deck, now, gridBeats);
        if (! start)
            return std::nullopt;
        first = std::llround((start->frame - deck.anchor.frame) / deck.framesPerBeat);
    }
    engine::Grid plays = deck;
    if (loopBeats != 0)
    {
        plays.loopBeats = loopBeats;
        plays.loopFirst = loopFirst;
    }
    std::vector<std::uint32_t> track;
    track.reserve(static_cast<std::size_t>(beats));
    for (int i = 0; i < beats; ++i)
        track.push_back(plays.beatAt(first + i).trackBeat);
    return cutOf(track, grid, longestMs);
}

// Blends what followed each stretch into the start of the one after it, and the last one's into the first: the take
// joins up as the deck played it. `audio` is the take, `tails` holds engine::kSeamFrames for each stretch.
inline void joinStretches(const DirectCut& cut, double rate, std::span<float> audio, std::span<const float> tails)
{
    constexpr std::size_t kSeam = 2 * static_cast<std::size_t>(engine::kSeamFrames);
    const std::size_t n = cut.stretches.size();
    for (std::size_t i = 0; i < n; ++i)
        engine::blendSeam(&audio[2 * static_cast<std::size_t>(cut.startOf((i + 1) % n, rate))], &tails[i * kSeam]);
}
} // namespace app
