// MP3, through dr_mp3's frame decoder. The frames are found here, so a part in the middle is decoded without reading
// what comes before: a file with one bitrate has its frames at a known distance, and any other has all its frame
// headers read once, which takes the whole file.
#include "media/DrLibs.h"
#include "media/TrackFile.h"

#include <algorithm>
#include <array>
#include <memory>
#include <optional>
#include <vector>

namespace media
{
namespace
{
constexpr std::size_t kHeader = 4;
// A frame's sound also needs up to 511 bytes of the frames before, and the overlap of the one before. At the lowest
// bitrates that is a few frames.
constexpr std::int64_t kRunUp = 10;
constexpr std::size_t kMostFrame = 2881; // bytes

struct Header
{
    int bitrate = 0, rate = 0, samples = 0; // samples in a frame, per channel
    std::size_t bytes = 0;
    bool padded = false;
};

std::optional<Header> parse(const std::uint8_t* h) noexcept
{
    if (h[0] != 0xff || (h[1] & 0xe0) != 0xe0)
        return std::nullopt;
    const int version = h[1] >> 3 & 3, layer = h[1] >> 1 & 3, bitrate = h[2] >> 4, rate = h[2] >> 2 & 3;
    if (version == 1 || layer != 1 || bitrate == 0 || bitrate == 15 || rate == 3) // layer III only
        return std::nullopt;
    static constexpr std::array<int, 15> kFull = {0, 32, 40, 48, 56, 64, 80, 96, 112, 128, 160, 192, 224, 256, 320};
    static constexpr std::array<int, 15> kHalf = {0, 8, 16, 24, 32, 40, 48, 56, 64, 80, 96, 112, 128, 144, 160};
    static constexpr std::array<int, 3> kRates = {44100, 48000, 32000};
    const bool full = version == 3;
    const auto at = static_cast<std::size_t>(bitrate);
    Header f;
    f.bitrate = full ? kFull[at] : kHalf[at];
    f.rate = kRates[static_cast<std::size_t>(rate)] / (full ? 1 : version == 2 ? 2 : 4);
    f.samples = full ? 1152 : 576;
    f.padded = (h[2] & 2) != 0;
    f.bytes = static_cast<std::size_t>(f.samples / 8 * f.bitrate * 1000 / f.rate) + (f.padded ? 1 : 0);
    return f;
}

class Mp3File final : public TrackFile
{
public:
    // `music` is the header of the first frame of sound, at `at`. `front` is an information frame before it, which
    // may have another bitrate.
    Mp3File(ByteSource& bytes, const Header& music, std::uint64_t at, std::optional<std::uint64_t> front)
        : TrackFile(Kind::Mp3, music.rate), bytes_(bytes), head_(music), start_(at), front_(front)
    {
    }

    // Finds where the frames are: false when they cannot be read
    bool map()
    {
        if (oneBitrate())
            return true;
        if (front_)
            at_.push_back(*front_);
        for (std::uint64_t at = start_; at + kHeader <= bytes_.size();)
        {
            const auto h = headerAt(at);
            if (! h)
            {
                if (! bytes_.error().empty())
                    return false;
                const auto next = find(at + 1);
                if (! next)
                    break;
                at = *next;
                continue;
            }
            at_.push_back(at);
            at += h->bytes;
        }
        return ! at_.empty();
    }

    // The first frame at or after `at`: a header with another right after its frame
    std::optional<std::uint64_t> find(std::uint64_t at)
    {
        for (const std::uint64_t stop = std::min(bytes_.size(), at + (std::uint64_t{64} << 10)); at + kHeader <= stop;
             ++at)
        {
            const auto h = headerAt(at);
            if (h && (at + h->bytes == bytes_.size() || headerAt(at + h->bytes)))
                return at;
        }
        return std::nullopt;
    }

    std::optional<Header> headerAt(std::uint64_t at)
    {
        std::array<std::uint8_t, kHeader> h{};
        if (! bytes_.read(at, h))
            return std::nullopt;
        const auto f = parse(h.data());
        return f && f->rate == head_.rate ? f : std::nullopt;
    }

    bool read(std::int64_t from, std::size_t frames, float* stereo) override
    {
        std::fill_n(stereo, 2 * frames, 0.0f);
        const std::int64_t samples = head_.samples, end = from + static_cast<std::int64_t>(frames);
        const std::int64_t first = std::max<std::int64_t>(from, 0) / samples;
        const std::int64_t last = std::min(count(), (end + samples - 1) / samples);
        if (end <= 0 || first >= last)
            return true;
        const std::int64_t begin = std::max<std::int64_t>(0, first - kRunUp);
        const auto place = position(begin);
        if (! place)
            return false;
        std::uint64_t at = *place;
        // Everything in one read, then the frames out of it
        const auto stopAt = last < count() ? position(last) : std::optional(bytes_.size());
        const std::uint64_t stop = std::min(bytes_.size(), stopAt.value_or(bytes_.size()) + kMostFrame);
        std::vector<std::uint8_t> data(static_cast<std::size_t>(stop - at));
        if (! bytes_.read(at, data))
            return false;
        auto decoder = std::make_unique<drmp3dec>();
        drmp3dec_init(decoder.get());
        std::array<float, DRMP3_MAX_SAMPLES_PER_FRAME> pcm{};
        std::size_t offset = 0;
        for (std::int64_t n = begin; n < last && offset + kHeader <= data.size(); ++n)
        {
            if (! at_.empty())
                offset = static_cast<std::size_t>(at_[static_cast<std::size_t>(n)] - at);
            const auto h = parse(data.data() + offset);
            if (! h)
                return false;
            const std::size_t size = std::min(h->bytes, data.size() - offset);
            drmp3dec_frame_info info{};
            const int got =
                drmp3dec_decode_frame(decoder.get(), data.data() + offset, static_cast<int>(size), pcm.data(), &info);
            offset += size;
            if (n < first || got <= 0) // the run-up, or a frame without its sound: silence
                continue;
            const auto channels = static_cast<std::size_t>(std::max(1, info.channels));
            const std::int64_t t = n * samples;
            const std::int64_t a = std::max(from, t), b = std::min(end, t + got);
            for (std::int64_t i = a; i < b; ++i)
            {
                const auto s = static_cast<std::size_t>(i - t) * channels;
                stereo[2 * (i - from)] = pcm[s];
                stereo[2 * (i - from) + 1] = pcm[s + (channels > 1 ? 1 : 0)];
            }
        }
        return true;
    }

private:
    // Bytes from one frame to the next, on average
    double step() const noexcept { return head_.samples * head_.bitrate * 125.0 / head_.rate; }

    // One bitrate from start to end, seen in places all over the file
    bool oneBitrate()
    {
        const auto frames = static_cast<std::int64_t>(static_cast<double>(bytes_.size() - start_) / step());
        constexpr std::int64_t kPlaces = 8;
        for (std::int64_t i = 1; i < kPlaces; ++i)
            if (! near(frames * i / kPlaces))
                return false;
        count_ = frames + (front_ ? 1 : 0);
        return true;
    }
    // Frame n of the music, in a file with one bitrate: an encoder pads a frame by a byte now and then to keep to the
    // average
    std::optional<std::uint64_t> near(std::int64_t n)
    {
        const auto about = start_ + static_cast<std::uint64_t>(static_cast<double>(n) * step());
        for (const int by : {0, 1, -1, 2, -2})
        {
            const std::uint64_t at = about + static_cast<std::uint64_t>(static_cast<std::int64_t>(by));
            if (at < start_)
                continue;
            const auto h = headerAt(at);
            if (h && h->bitrate == head_.bitrate && (at + h->bytes >= bytes_.size() || headerAt(at + h->bytes)))
                return at;
        }
        return std::nullopt;
    }
    std::int64_t count() const noexcept { return at_.empty() ? count_ : static_cast<std::int64_t>(at_.size()); }
    std::optional<std::uint64_t> position(std::int64_t n)
    {
        if (! at_.empty())
            return at_[static_cast<std::size_t>(n)];
        if (! front_)
            return near(n);
        return n == 0 ? front_ : near(n - 1);
    }

    ByteSource& bytes_;
    Header head_;
    std::uint64_t start_;
    std::optional<std::uint64_t> front_;
    std::int64_t count_ = 0;        // the frames of a file with one bitrate
    std::vector<std::uint64_t> at_; // where each frame is, for the others
};
} // namespace

base::Result<std::unique_ptr<TrackFile>> openMp3(ByteSource& bytes)
{
    using R = base::Result<std::unique_ptr<TrackFile>>;
    const auto broken = [&] { return R::failure(bytes.error().empty() ? "The MP3 file is broken" : bytes.error()); };
    std::uint64_t at = 0;
    std::array<std::uint8_t, 10> tag{};
    while (bytes.read(at, tag) && tag[0] == 'I' && tag[1] == 'D' && tag[2] == '3')
    {
        const std::uint32_t size = static_cast<std::uint32_t>(tag[6] & 127) << 21 |
                                   static_cast<std::uint32_t>(tag[7] & 127) << 14 |
                                   static_cast<std::uint32_t>(tag[8] & 127) << 7 | (tag[9] & 127u);
        at += 10 + std::uint64_t{size} + ((tag[5] & 0x10) != 0 ? 10 : 0);
    }
    // The first frame tells the rate, which the others then have to match
    for (const std::uint64_t stop = std::min(bytes.size(), at + (std::uint64_t{64} << 10)); at + kHeader <= stop; ++at)
    {
        std::array<std::uint8_t, kHeader> h{};
        if (! bytes.read(at, h))
            return broken();
        const auto first = parse(h.data());
        if (! first)
            continue;
        const std::uint64_t next = at + first->bytes;
        auto file = std::make_unique<Mp3File>(bytes, *first, at, std::nullopt);
        const auto second = file->headerAt(next);
        if (! second)
            continue;
        if (second->bitrate != first->bitrate)
            file = std::make_unique<Mp3File>(bytes, *second, next, at);
        if (! file->map())
            return broken();
        return R(std::move(file));
    }
    return broken();
}
} // namespace media
