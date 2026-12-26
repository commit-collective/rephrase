#include "link/Analysis.h"

#include <algorithm>
#include <cmath>

namespace prolink
{
namespace
{
using Bytes = std::span<const std::uint8_t>;

bool has(Bytes d, std::size_t at, std::size_t n) noexcept
{
    return at <= d.size() && n <= d.size() - at;
}
std::uint32_t be16(Bytes d, std::size_t at) noexcept
{
    return has(d, at, 2) ? d[at] << 8 | d[at + 1] : 0;
}
std::uint32_t be32(Bytes d, std::size_t at) noexcept
{
    return has(d, at, 4) ? static_cast<std::uint32_t>(d[at]) << 24 |
                               static_cast<std::uint32_t>(d[at + 1] << 16 | d[at + 2] << 8 | d[at + 3])
                         : 0;
}
bool tagIs(Bytes d, std::size_t at, const char (&name)[5]) noexcept
{
    return has(d, at, 4) && std::equal(name, name + 4, d.begin() + static_cast<std::ptrdiff_t>(at));
}

// A section's entries: `count` of `size` bytes from its header's end, all inside the section.
bool entries(Bytes tag, std::size_t header, std::size_t count, std::size_t size, std::size_t most)
{
    return count <= most && header <= tag.size() && count * size <= tag.size() - header;
}

bool grid(Bytes tag, std::size_t header, TrackWave& wave)
{
    const std::size_t count = be32(tag, 20);
    if (header < 24 || ! entries(tag, header, count, 8, kMostBeats))
        return false;
    wave.grid.clear();
    wave.grid.reserve(count);
    for (std::size_t i = 0; i < count; ++i)
    {
        const std::size_t at = header + 8 * i;
        const GridBeat b{be32(tag, at + 4), static_cast<std::uint16_t>(be16(tag, at + 2)),
                         static_cast<std::uint8_t>(std::clamp<std::uint32_t>(be16(tag, at), 0, 4))};
        if (! wave.grid.empty() && b.timeMs < wave.grid.back().timeMs) // the times only go forward
            return false;
        wave.grid.push_back(b);
    }
    return true;
}

// `count` columns of a byte, the height in its low five bits, or of two with `colour`: red, green and blue in three
// bits each from the top, then the height. A colour says how strong its band is, whatever the height.
bool columns(Bytes tag, std::size_t header, std::size_t count, bool colour, std::vector<base::WaveColumn>& out)
{
    if (! entries(tag, header, count, colour ? 2 : 1, kMostColumns))
        return false;
    out.resize(count);
    for (std::size_t i = 0; i < count; ++i)
    {
        const std::uint32_t v = colour ? be16(tag, header + 2 * i) >> 2 : tag[header + i];
        const std::uint32_t height = v & 0x1F;
        const auto band = [&](int shift)
        { return static_cast<std::uint8_t>(colour ? (v >> shift & 7) * height * 255 / (7 * 31) : 0); };
        out[i] = {static_cast<std::uint8_t>(height * 255 / 31), band(11), band(8), band(5)};
    }
    return true;
}
} // namespace

bool readAnalysis(Bytes file, std::uint32_t durationMs, TrackWave& wave)
{
    if (! tagIs(file, 0, "PMAI"))
        return false;
    const std::size_t first = be32(file, 4), length = std::min<std::size_t>(be32(file, 8), file.size());
    if (first < 12 || first > length)
        return false;
    file = file.first(length);
    std::vector<base::WaveColumn> read;
    for (std::size_t at = first; has(file, at, 12);)
    {
        const std::size_t header = be32(file, at + 4), size = be32(file, at + 8);
        if (size < 12 || header < 12 || header > size || ! has(file, at, size))
            return false;
        const Bytes tag = file.subspan(at, size);
        if (tagIs(tag, 0, "PQTZ"))
        {
            if (! grid(tag, header, wave))
                return false;
        }
        else if (tagIs(tag, 0, "PWV3") || tagIs(tag, 0, "PWV5"))
        {
            const bool colour = tagIs(tag, 0, "PWV5");
            if (header < 20 || be32(tag, 12) != (colour ? 2u : 1u))
                return false;
            // Both have the same columns, whichever comes first: the colour ones are kept
            if (! wave.detailed || colour)
            {
                if (! columns(tag, header, be32(tag, 16), colour, read))
                    return false;
                wave.columns.swap(read);
                wave.perSecond = 150;
                wave.detailed = true;
            }
        }
        else if (tagIs(tag, 0, "PWAV") && ! wave.detailed && durationMs > 0)
        {
            if (header < 16 || ! columns(tag, header, be32(tag, 12), false, read) || read.empty())
                return false;
            wave.columns.swap(read);
            wave.perSecond = static_cast<double>(wave.columns.size()) * 1000.0 / durationMs;
        }
        at += size;
    }
    return true;
}

double positionMs(const TrackWave& wave, std::uint32_t beat, double sinceBeatMs, double pitchPercent)
{
    if (beat == 0 || beat > wave.grid.size())
        return -1;
    return wave.grid[beat - 1].timeMs + std::max(sinceBeatMs, 0.0) * (1 + pitchPercent / 100);
}
} // namespace prolink
