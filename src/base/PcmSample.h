// A sample of an audio file as floating point, 1.0 at full scale. Plain code.
#pragma once

#include <cmath>
#include <cstdint>

namespace base
{
// The unsigned number in `bytes` bytes, 1 to 4
inline std::uint32_t fileNumber(const std::uint8_t* p, int bytes, bool bigEndian) noexcept
{
    std::uint32_t v = 0;
    for (int i = 0; i < bytes; ++i)
        v = v << 8 | p[bigEndian ? i : bytes - 1 - i];
    return v;
}

// A whole-number sample of 16, 24 or 32 bits, as fileNumber() reads it
inline float pcmSample(std::uint32_t v, int bits) noexcept
{
    // Up to the top of 32 bits, so the sign is where it belongs
    return static_cast<float>(static_cast<std::int32_t>(v << (32 - bits))) * 0x1p-31f;
}

// The loudest sample in floating point that is still audio
inline constexpr float kLoudestSample = 16.0f;

// False too for one that is not a number, which would silence the whole mix
inline bool isAudio(float v) noexcept
{
    return std::abs(v) <= kLoudestSample;
}

// A sample read from a file, silence for one that is not audio
inline float realSample(float v) noexcept
{
    return isAudio(v) ? v : 0.0f;
}
} // namespace base
