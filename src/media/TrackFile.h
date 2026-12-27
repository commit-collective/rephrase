// A track's audio out of its file: WAV, AIFF, FLAC or MP3. Any part of it is decoded without what comes before, so a
// take of a few bars reads a few bars. Its frame 0 is the first the file decodes to: nothing is skipped for an MP3's
// encoder delay (media/Clip.h finds where the track's own time starts).
#pragma once

#include "base/Result.h"
#include "media/ByteSource.h"

#include <cstddef>
#include <cstdint>
#include <memory>

namespace media
{
class TrackFile
{
public:
    enum class Kind : std::uint8_t
    {
        Wav,
        Aiff,
        Flac,
        Mp3,
    };

    virtual ~TrackFile() = default;
    TrackFile(const TrackFile&) = delete;
    TrackFile& operator=(const TrackFile&) = delete;

    Kind kind() const noexcept { return kind_; }
    double rate() const noexcept { return rate_; }
    // Frames [from, from + frames) as interleaved stereo, silence outside the track. False when they do not read.
    virtual bool read(std::int64_t from, std::size_t frames, float* stereo) = 0;

    // The file in `bytes`, told by what it holds, not by its name. `bytes` must outlive it.
    static base::Result<std::unique_ptr<TrackFile>> open(ByteSource& bytes);

protected:
    TrackFile(Kind kind, double rate) noexcept : kind_(kind), rate_(rate) {}

private:
    Kind kind_;
    double rate_;
};

// "MP3", for the log
const char* kindName(TrackFile::Kind kind) noexcept;

// The kinds' own openers, for open(). Each fails with a reason to show.
base::Result<std::unique_ptr<TrackFile>> openPcm(ByteSource& bytes);
base::Result<std::unique_ptr<TrackFile>> openFlac(ByteSource& bytes);
base::Result<std::unique_ptr<TrackFile>> openMp3(ByteSource& bytes);
} // namespace media
