// A take's stems outside the engine: their names, as the stems' service and the session files have them, and one stem
// as stereo audio of its own, in and out of the buffer that holds them all (engine/Stems.h). Plain code.
#pragma once

#include "engine/Stems.h"

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include <new>
#include <span>
#include <string_view>

namespace app
{
// In engine::Stem's order
inline constexpr std::array<std::string_view, engine::kStems> kStemNames{"drums", "bass", "vocals", "other"};

inline constexpr std::size_t stemFloats(std::uint32_t frames) noexcept
{
    return static_cast<std::size_t>(engine::kStemChannels) * frames;
}

// Room for every stem of a take of `frames` frames, for putStem() to fill, or nullptr when there is no memory for it
inline std::unique_ptr<float[]> makeStems(std::uint32_t frames)
{
    return std::unique_ptr<float[]>(new (std::nothrow) float[stemFloats(frames)]);
}

// The loudest sample of a stem that is still audio
inline constexpr float kLoudestStem = 16.0f;

// Puts a stem's stereo samples, as they are in its file, among the others. False when they are not the take's length
// or not audio: one that is not a number would silence the whole mix.
inline bool putStem(float* stems, int stem, std::span<const std::byte> samples, std::uint32_t frames) noexcept
{
    if (samples.size() != 2 * sizeof(float) * static_cast<std::size_t>(frames))
        return false;
    bool audio = true;
    const std::byte* from = samples.data();
    float* to = stems + 2 * static_cast<std::size_t>(stem);
    for (std::uint32_t i = 0; i < frames; ++i, from += 2 * sizeof(float), to += engine::kStemChannels)
    {
        std::memcpy(to, from, 2 * sizeof(float));
        audio = audio && std::abs(to[0]) <= kLoudestStem && std::abs(to[1]) <= kLoudestStem;
    }
    return audio;
}

inline void takeStem(const float* stems, int stem, float* stereo, std::uint32_t frames) noexcept
{
    for (std::size_t i = 0; i < frames; ++i)
        for (std::size_t side = 0; side < 2; ++side)
            stereo[2 * i + side] = stems[i * engine::kStemChannels + 2 * static_cast<std::size_t>(stem) + side];
}
} // namespace app
