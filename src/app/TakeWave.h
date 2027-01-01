// A take's waveform, read from its audio a few parts at a time so the screen never waits for it. Tested on the host
// (tests/wave_test.cpp).
#pragma once

#include "base/WaveColumn.h"
#include "engine/WaveSplitter.h"

#include <algorithm>
#include <array>
#include <cmath>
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

// The same of a split take's stems (engine/Stems.h), a waveform each, from the part `next`. They are drawn in one
// colour, so only their levels are read. A frame of them is several times the size of a take's, and counts for two.
template <std::size_t Parts, std::size_t Stems>
void readStemParts(const float* stems, std::size_t frames,
                   std::array<std::array<base::WaveColumn, Parts>, Stems>& waves, std::size_t& next,
                   std::uint32_t& budget)
{
    constexpr std::size_t kChannels = 2 * Stems; // left and right of each stem
    for (; next < Parts && budget > 0; ++next)
    {
        const std::size_t from = frames * next / Parts, to = frames * (next + 1) / Parts;
        std::array<float, kChannels> peaks{};
        for (const float* at = stems + from * kChannels; at != stems + to * kChannels; at += kChannels)
            for (std::size_t c = 0; c < kChannels; ++c)
                peaks[c] = std::max(peaks[c], std::fabs(at[c]));
        for (std::size_t s = 0; s < Stems; ++s)
            waves[s][next] = {.level = base::WaveColumn::scaled(std::max(peaks[2 * s], peaks[2 * s + 1]))};
        budget -= std::min(budget, static_cast<std::uint32_t>(2 * (to - from)));
    }
}

// The waveforms of a split take's stems with their bands, to add up as they are heard
template <std::size_t Parts, std::size_t Stems> struct StemColumns
{
    std::array<std::array<base::WaveColumn, Parts>, Stems> waves{};
    std::array<engine::WaveSplitter, Stems> split{};
    std::size_t next = 0; // the part that comes next

    // Reads its next parts while the budget lasts. A frame costs about what a take's does for each of the stems.
    void read(const float* stems, std::size_t frames, double rate, std::uint32_t& budget)
    {
        if (next == 0)
            split.fill(engine::WaveSplitter(rate));
        for (; next < Parts && budget > 0; ++next)
        {
            const std::size_t from = frames * next / Parts, to = frames * (next + 1) / Parts;
            for (std::size_t s = 0; s < Stems; ++s)
            {
                const float* at = stems + 2 * (from * Stems + s);
                for (std::size_t f = from; f < to; ++f, at += 2 * Stems)
                    split[s].add(at[0], at[1]);
                waves[s][next] = split[s].take();
            }
            budget -= std::min(budget, static_cast<std::uint32_t>(Stems * (to - from)));
        }
    }

    // Part `i` with each stem at its gain. Stems seldom peak together, so their powers add up. It stays within `whole`,
    // the same part of the take, and keeps its own colour.
    base::WaveColumn heard(std::size_t i, const std::array<float, Stems>& gains, const base::WaveColumn& whole) const
    {
        std::array<float, 4> power{};
        for (std::size_t s = 0; s < Stems; ++s)
        {
            const auto& c = waves[s][i];
            const std::array<std::uint8_t, 4> own{c.level, c.low, c.mid, c.high};
            for (std::size_t k = 0; k < own.size(); ++k)
            {
                const float x = gains[s] * static_cast<float>(own[k]);
                power[k] += x * x;
            }
        }
        const float level = std::sqrt(power[0]), most = static_cast<float>(whole.level);
        const float share = level > most ? most / level : 1;
        const auto fit = [&](float x) { return base::nearest(std::min(std::sqrt(x) * share, 255.0f)); };
        return {fit(power[0]), fit(power[1]), fit(power[2]), fit(power[3])};
    }
};

// All the SLICE page's waveform needs of a take, read once and kept while the take is on its pad, so that the page
// opens on it at once. The take as it was recorded comes first, then its stems when it has some.
template <std::size_t Parts, std::size_t Stems> struct TakeDetail
{
    std::uint32_t id = 0;           // the take it is of, 0 for none
    const float* stemsOf = nullptr; // the stems' audio
    std::array<base::WaveColumn, Parts> whole{};
    WaveRead at;
    StemColumns<Parts, Stems> stems;

    // It is of this take from now on. What was read of another is dropped.
    void of(std::uint32_t take, const float* itsStems)
    {
        if (take != id)
        {
            id = take;
            at.next = 0;
            stems.next = 0;
        }
        if (itsStems != stemsOf)
        {
            stemsOf = itsStems;
            stems.next = 0;
        }
    }
    void read(const float* audio, std::size_t frames, double rate, std::uint32_t& budget)
    {
        (void)readParts(audio, frames, rate, whole, at, budget);
        if (stemsOf != nullptr && at.next == Parts)
            stems.read(stemsOf, frames, rate, budget);
    }
};
} // namespace app
