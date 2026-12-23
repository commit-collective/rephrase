// A take's stems outside the engine: their names, as the stems' service and the session files have them, and one stem
// as stereo audio of its own, in and out of the buffer that holds them all (engine/Stems.h). Plain code.
#pragma once

#include "engine/Stems.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <new>
#include <string_view>

namespace app
{
// In engine::Stem's order
inline constexpr std::array<std::string_view, engine::kStems> kStemNames{"drums", "bass", "vocals", "other"};

inline constexpr std::size_t stemFloats(std::uint32_t frames) noexcept
{
    return static_cast<std::size_t>(engine::kStemChannels) * frames;
}

// Room for every stem of a take of `frames` frames, silent, or nullptr when there is no memory for it
inline std::unique_ptr<float[]> makeStems(std::uint32_t frames)
{
    return std::unique_ptr<float[]>(new (std::nothrow) float[stemFloats(frames)]());
}

inline void putStem(float* stems, int stem, const float* stereo, std::uint32_t frames) noexcept
{
    for (std::size_t i = 0; i < frames; ++i)
        for (std::size_t side = 0; side < 2; ++side)
            stems[i * engine::kStemChannels + 2 * static_cast<std::size_t>(stem) + side] = stereo[2 * i + side];
}

inline void takeStem(const float* stems, int stem, float* stereo, std::uint32_t frames) noexcept
{
    for (std::size_t i = 0; i < frames; ++i)
        for (std::size_t side = 0; side < 2; ++side)
            stereo[2 * i + side] = stems[i * engine::kStemChannels + 2 * static_cast<std::size_t>(stem) + side];
}
} // namespace app
