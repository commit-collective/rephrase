// WAV and AIFF: 16, 24 or 32 bits, or 32 bits of floating point.
#include "media/TrackFile.h"

#include <array>
#include <bit>
#include <cmath>
#include <string_view>
#include <vector>

namespace media
{
namespace
{
struct Layout
{
    std::uint64_t at = 0;     // the first sample's byte
    std::uint64_t frames = 0; // in the file
    int channels = 0, bits = 0;
    bool real = false, bigEndian = false;
    double rate = 0;
};

std::uint32_t number(const std::uint8_t* p, int bytes, bool bigEndian) noexcept
{
    std::uint32_t v = 0;
    for (int i = 0; i < bytes; ++i)
        v = v << 8 | p[bigEndian ? i : bytes - 1 - i];
    return v;
}

// An AIFF's rate, an 80-bit number
double extended(const std::uint8_t* p) noexcept
{
    const int exponent = static_cast<int>(number(p, 2, true) & 0x7fff) - 16383;
    return std::ldexp(static_cast<double>(number(p + 2, 4, true)), exponent - 31);
}

class PcmFile final : public TrackFile
{
public:
    PcmFile(Kind kind, ByteSource& bytes, const Layout& l) : TrackFile(kind, l.rate), bytes_(bytes), l_(l) {}

    bool read(std::int64_t from, std::size_t frames, float* stereo) override
    {
        const auto total = static_cast<std::int64_t>(l_.frames), end = from + static_cast<std::int64_t>(frames);
        const std::int64_t first = std::clamp<std::int64_t>(from, 0, total), last = std::clamp(end, first, total);
        std::fill_n(stereo, 2 * frames, 0.0f);
        const auto sample = static_cast<std::size_t>(l_.bits / 8),
                   frame = sample * static_cast<std::size_t>(l_.channels);
        std::vector<std::uint8_t> raw(static_cast<std::size_t>(last - first) * frame);
        if (! bytes_.read(l_.at + static_cast<std::uint64_t>(first) * frame, raw))
            return false;
        float* out = stereo + 2 * (first - from);
        const std::size_t right = l_.channels > 1 ? sample : 0;
        for (std::size_t at = 0; at < raw.size(); at += frame, out += 2)
        {
            out[0] = value(raw.data() + at);
            out[1] = value(raw.data() + at + right);
        }
        return true;
    }

private:
    float value(const std::uint8_t* p) const noexcept
    {
        const std::uint32_t v = number(p, l_.bits / 8, l_.bigEndian);
        if (l_.real)
        {
            const auto f = std::bit_cast<float>(v);
            return std::isfinite(f) ? f : 0.0f;
        }
        // Up to the top of 32 bits, so the sign is where it belongs
        return static_cast<float>(static_cast<std::int32_t>(v << (32 - l_.bits))) * 0x1p-31f;
    }

    ByteSource& bytes_;
    Layout l_;
};
} // namespace

base::Result<std::unique_ptr<TrackFile>> openPcm(ByteSource& bytes)
{
    using R = base::Result<std::unique_ptr<TrackFile>>;
    std::array<std::uint8_t, 4> form{};
    if (! bytes.read(0, form))
        return R::failure("The file is too short");
    const bool aiff = form[0] == 'F';
    Layout l;
    l.bigEndian = aiff;
    std::uint64_t dataBytes = 0;
    for (std::uint64_t at = 12; at + 8 <= bytes.size();)
    {
        std::array<std::uint8_t, 8> head{};
        if (! bytes.read(at, head))
            return R::failure(bytes.error());
        const std::string_view name(reinterpret_cast<const char*>(head.data()), 4);
        const std::uint64_t size = number(head.data() + 4, 4, aiff), body = at + 8;
        if (name == "fmt " || name == "COMM")
        {
            std::array<std::uint8_t, 26> f{};
            const auto most = std::min<std::uint64_t>({f.size(), size, bytes.size() - body});
            if (! bytes.read(body, std::span(f).first(static_cast<std::size_t>(most))))
                return R::failure(bytes.error());
            if (aiff)
            {
                l.channels = static_cast<int>(number(f.data(), 2, true));
                l.bits = static_cast<int>(number(f.data() + 6, 2, true));
                l.rate = extended(f.data() + 8);
                const std::string_view packed(reinterpret_cast<const char*>(f.data() + 18), 4);
                const bool plain = most < 22 || packed == "NONE" || packed == "sowt";
                l.real = ! plain && (packed == "fl32" || packed == "FL32");
                if (! plain && ! l.real)
                    return R::failure("A compressed AIFF is not read");
                l.bigEndian = most < 22 || packed != "sowt";
            }
            else
            {
                std::uint32_t format = number(f.data(), 2, false);
                if (format == 0xfffe && most >= 26) // extensible: the format is in its GUID
                    format = number(f.data() + 24, 2, false);
                l.channels = static_cast<int>(number(f.data() + 2, 2, false));
                l.rate = number(f.data() + 4, 4, false);
                l.bits = static_cast<int>(number(f.data() + 14, 2, false));
                l.real = format == 3;
                if (format != 1 && format != 3)
                    return R::failure("A compressed WAV is not read");
            }
        }
        else if (name == "data" || name == "SSND")
        {
            const std::uint64_t skip = aiff ? 8 : 0; // an offset and a block size, both 0 in practice
            l.at = body + skip;
            // A file still being written says 0 or too much
            const std::uint64_t left = bytes.size() - std::min(bytes.size(), l.at);
            dataBytes = size > skip ? std::min(size - skip, left) : left;
        }
        if (l.at != 0 && l.channels != 0)
            break;
        at = body + size + (size & 1);
    }
    const bool depth = l.real ? l.bits == 32 : l.bits == 16 || l.bits == 24 || l.bits == 32;
    if (l.at == 0 || l.channels < 1 || l.channels > 8 || ! depth || l.rate < 8000 || l.rate > 384000)
        return R::failure("The file's audio format is not read");
    l.frames = dataBytes / static_cast<std::uint64_t>(l.channels * l.bits / 8);
    return R(std::make_unique<PcmFile>(aiff ? TrackFile::Kind::Aiff : TrackFile::Kind::Wav, bytes, l));
}
} // namespace media
