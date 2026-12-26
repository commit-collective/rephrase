// A take's waveform, read from its audio a few parts at a time so the screen never waits for it. Tested on the host
// (tests/wave_test.cpp).
#pragma once

#include "base/WaveColumn.h"
#include "engine/WaveSplitter.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <span>

namespace app
{
// How far a take's waveform is read
struct WaveRead
{
    std::size_t next = 0; // the part that comes next
    engine::WaveSplitter split{};
};

// Reads the parts of a stereo take into `parts`, from where `at` is, while the turn's budget of frames lasts. Gives
// the loudest sample of the parts it read.
inline float readParts(const float* buffer, std::size_t frames, double rate, std::span<base::WaveColumn> parts,
                       WaveRead& at, std::uint32_t& budget)
{
    float loudest = 0;
    if (at.next == 0)
        at.split = engine::WaveSplitter(rate);
    for (; at.next < parts.size() && budget > 0; ++at.next)
    {
        const std::size_t from = frames * at.next / parts.size(), to = frames * (at.next + 1) / parts.size();
        for (std::size_t f = from; f < to; ++f)
            at.split.add(buffer[2 * f], buffer[2 * f + 1]);
        loudest = std::max(loudest, at.split.peak());
        parts[at.next] = at.split.take();
        budget -= std::min(budget, static_cast<std::uint32_t>(to - from));
    }
    return loudest;
}
} // namespace app
