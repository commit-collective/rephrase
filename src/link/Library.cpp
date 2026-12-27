#include "link/Library.h"

#include <algorithm>

namespace prolink
{
namespace
{
constexpr std::uint32_t kTracks = 0, kArtists = 2;             // table types
constexpr std::size_t kAnalysis = 14, kTitle = 17, kFile = 20; // the track row's 15th, 18th and 21st strings
constexpr std::size_t kRows = 0x28;                            // where a data page's rows start

using Bytes = std::span<const std::uint8_t>;

bool has(Bytes d, std::size_t at, std::size_t n) noexcept
{
    return at <= d.size() && n <= d.size() - at;
}
std::uint32_t u8(Bytes d, std::size_t at) noexcept
{
    return has(d, at, 1) ? d[at] : 0;
}
std::uint32_t u16(Bytes d, std::size_t at) noexcept
{
    return has(d, at, 2) ? d[at] | d[at + 1] << 8 : 0;
}
std::uint32_t u32(Bytes d, std::size_t at) noexcept
{
    return has(d, at, 4) ? static_cast<std::uint32_t>(d[at] | d[at + 1] << 8 | d[at + 2] << 16) |
                               static_cast<std::uint32_t>(d[at + 3]) << 24
                         : 0;
}

void appendUtf8(std::string& out, char32_t c)
{
    if (c < 0x80)
        out += static_cast<char>(c);
    else if (c < 0x800)
    {
        out += static_cast<char>(0xC0 | c >> 6);
        out += static_cast<char>(0x80 | (c & 0x3F));
    }
    else if (c < 0x10000)
    {
        out += static_cast<char>(0xE0 | c >> 12);
        out += static_cast<char>(0x80 | (c >> 6 & 0x3F));
        out += static_cast<char>(0x80 | (c & 0x3F));
    }
    else
    {
        out += static_cast<char>(0xF0 | c >> 18);
        out += static_cast<char>(0x80 | (c >> 12 & 0x3F));
        out += static_cast<char>(0x80 | (c >> 6 & 0x3F));
        out += static_cast<char>(0x80 | (c & 0x3F));
    }
}

// Calls row(page, start) for each row present in the table of `type`, until it returns true.
template <typename Row> void eachRow(Bytes pdb, std::uint32_t type, Row row)
{
    const std::size_t size = u32(pdb, 4), tables = u32(pdb, 8);
    if (size < 0x100 || size > 0x10000 || tables > 64)
        return;
    std::uint32_t first = 0, last = 0;
    bool found = false;
    for (std::size_t t = 0; t < tables && ! found; ++t)
    {
        const std::size_t at = 0x1c + 16 * t;
        if (u32(pdb, at) == type && has(pdb, at, 16))
        {
            first = u32(pdb, at + 8);
            last = u32(pdb, at + 12);
            found = true;
        }
    }
    if (! found)
        return;
    const std::size_t pages = pdb.size() / size;
    std::uint32_t n = first;
    for (std::size_t visited = 0; visited < pages && n < pages; ++visited) // a chain that loops ends here
    {
        const Bytes page = pdb.subspan(n * size, size);
        if (u32(page, 4) != n || u32(page, 8) != type)
            return;
        if ((page[0x1b] & 0x40) == 0) // a data page
        {
            const std::size_t offsets = (page[0x18] | page[0x19] << 8) & 0x1FFF;
            for (std::size_t r = 0; r < offsets; ++r)
            {
                const std::size_t group = r / 16, bit = r % 16;
                if (36 * (group + 1) > size)
                    break;
                const std::size_t base = size - 36 * (group + 1);
                if ((u16(page, base + 32) >> bit & 1) == 0)
                    continue;
                const std::size_t start = kRows + u16(page, base + 2 * (15 - bit));
                if (start < size && row(page, start))
                    return;
            }
        }
        if (n == last)
            return;
        n = u32(page, 0x0c);
    }
}
} // namespace

std::string deviceString(Bytes data, std::size_t at, std::size_t longest)
{
    std::string out;
    if (! has(data, at, 1))
        return out;
    const std::uint8_t kind = data[at];
    if (kind & 1) // short ASCII: the length counts the flag byte
    {
        const std::size_t length = kind >> 1;
        if (length >= 1 && has(data, at, length))
            out.assign(reinterpret_cast<const char*>(data.data() + at + 1), length - 1);
        return out;
    }
    const std::size_t length = u16(data, at + 1); // the whole field: the flag, the length, a pad and the text
    if (length < 4 || ! has(data, at, length))
        return out;
    const Bytes text = data.subspan(at + 4, length - 4);
    if (kind == 0x90)
    {
        for (std::size_t i = 0; i + 1 < text.size(); i += 2)
        {
            char32_t c = static_cast<char32_t>(text[i] | text[i + 1] << 8);
            if (c >= 0xD800 && c < 0xDC00 && i + 3 < text.size())
            {
                const char32_t low = static_cast<char32_t>(text[i + 2] | text[i + 3] << 8);
                if (low >= 0xDC00 && low < 0xE000)
                {
                    c = 0x10000 + ((c - 0xD800) << 10) + (low - 0xDC00);
                    i += 2;
                }
            }
            if (c == 0)
                break;
            appendUtf8(out, c >= 0xD800 && c < 0xE000 ? U'\uFFFD' : c);
            if (out.size() >= longest)
                break;
        }
    }
    else
        out.assign(reinterpret_cast<const char*>(text.data()), std::min(text.size(), longest));
    return out;
}

std::optional<TrackText> findTrack(Bytes pdb, std::uint32_t id)
{
    std::optional<TrackText> track;
    std::uint32_t artist = 0;
    eachRow(pdb, kTracks,
            [&](Bytes page, std::size_t start)
            {
                if (! has(page, start, 0x5e + 2 * 21) || u32(page, start + 0x48) != id)
                    return false;
                track.emplace();
                track->title = deviceString(page, start + u16(page, start + 0x5e + 2 * kTitle));
                track->analysis = deviceString(page, start + u16(page, start + 0x5e + 2 * kAnalysis));
                track->file = deviceString(page, start + u16(page, start + 0x5e + 2 * kFile), kLongestPath);
                track->durationMs = u16(page, start + 0x54) * 1000;
                artist = u32(page, start + 0x44);
                return true;
            });
    if (track && artist != 0)
        eachRow(pdb, kArtists,
                [&](Bytes page, std::size_t start)
                {
                    if (! has(page, start, 0x0c) || u32(page, start + 4) != artist)
                        return false;
                    const bool far = u16(page, start) == 0x64; // a name further than 255 bytes into the row
                    track->artist = deviceString(page, start + (far ? u16(page, start + 0x0a) : u8(page, start + 9)));
                    return true;
                });
    return track;
}
} // namespace prolink
