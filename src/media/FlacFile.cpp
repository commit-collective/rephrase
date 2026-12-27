// FLAC, through dr_flac.
#include "media/DrLibs.h"
#include "media/TrackFile.h"

#include <algorithm>
#include <vector>

namespace media
{
namespace
{
// dr_flac's view of the file
struct Reader
{
    ByteSource& bytes;
    std::uint64_t at = 0;

    static std::size_t read(void* self, void* out, std::size_t count)
    {
        auto& r = *static_cast<Reader*>(self);
        const auto n = static_cast<std::size_t>(std::min<std::uint64_t>(count, r.bytes.size() - r.at));
        if (! r.bytes.read(r.at, {static_cast<std::uint8_t*>(out), n}))
            return 0;
        r.at += n;
        return n;
    }
    static drflac_bool32 seek(void* self, int offset, drflac_seek_origin origin)
    {
        auto& r = *static_cast<Reader*>(self);
        const auto from = static_cast<std::int64_t>(origin == DRFLAC_SEEK_SET   ? 0
                                                    : origin == DRFLAC_SEEK_CUR ? r.at
                                                                                : r.bytes.size());
        const std::int64_t to = from + offset;
        if (to < 0 || static_cast<std::uint64_t>(to) > r.bytes.size())
            return DRFLAC_FALSE;
        r.at = static_cast<std::uint64_t>(to);
        return DRFLAC_TRUE;
    }
    static drflac_bool32 tell(void* self, drflac_int64* at)
    {
        *at = static_cast<drflac_int64>(static_cast<Reader*>(self)->at);
        return DRFLAC_TRUE;
    }
};

struct Close
{
    void operator()(drflac* f) const noexcept { drflac_close(f); }
};
using Decoder = std::unique_ptr<drflac, Close>;

class FlacFile final : public TrackFile
{
public:
    FlacFile(std::unique_ptr<Reader> reader, Decoder decoder)
        : TrackFile(Kind::Flac, decoder->sampleRate), reader_(std::move(reader)), decoder_(std::move(decoder))
    {
    }

    bool read(std::int64_t from, std::size_t frames, float* stereo) override
    {
        const auto total = static_cast<std::int64_t>(decoder_->totalPCMFrameCount);
        const std::int64_t end = from + static_cast<std::int64_t>(frames);
        const std::int64_t first = std::clamp<std::int64_t>(from, 0, total), last = std::clamp(end, first, total);
        std::fill_n(stereo, 2 * frames, 0.0f);
        if (first == last)
            return true;
        const auto count = static_cast<std::size_t>(last - first), channels = std::size_t{decoder_->channels};
        std::vector<float> samples(count * channels);
        if (! drflac_seek_to_pcm_frame(decoder_.get(), static_cast<drflac_uint64>(first)) ||
            drflac_read_pcm_frames_f32(decoder_.get(), count, samples.data()) != count)
            return false;
        float* out = stereo + 2 * (first - from);
        for (std::size_t i = 0; i < count; ++i)
        {
            out[2 * i] = samples[i * channels];
            out[2 * i + 1] = samples[i * channels + (channels > 1 ? 1 : 0)];
        }
        return true;
    }

private:
    std::unique_ptr<Reader> reader_; // the decoder holds its address
    Decoder decoder_;
};
} // namespace

base::Result<std::unique_ptr<TrackFile>> openFlac(ByteSource& bytes)
{
    using R = base::Result<std::unique_ptr<TrackFile>>;
    auto reader = std::make_unique<Reader>(Reader{bytes});
    Decoder decoder(drflac_open(Reader::read, Reader::seek, Reader::tell, reader.get(), nullptr));
    if (! decoder || decoder->totalPCMFrameCount == 0 || decoder->channels == 0)
        return R::failure(bytes.error().empty() ? "The FLAC file is broken" : bytes.error());
    return R(std::make_unique<FlacFile>(std::move(reader), std::move(decoder)));
}
} // namespace media
