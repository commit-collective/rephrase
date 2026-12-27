#include "media/TrackFile.h"

#include <array>
#include <string_view>

namespace media
{
const char* kindName(TrackFile::Kind kind) noexcept
{
    switch (kind)
    {
    case TrackFile::Kind::Wav:
        return "WAV";
    case TrackFile::Kind::Aiff:
        return "AIFF";
    case TrackFile::Kind::Flac:
        return "FLAC";
    case TrackFile::Kind::Mp3:
        return "MP3";
    }
    return "";
}

base::Result<std::unique_ptr<TrackFile>> TrackFile::open(ByteSource& bytes)
{
    using R = base::Result<std::unique_ptr<TrackFile>>;
    std::array<std::uint8_t, 12> head{};
    if (! bytes.read(0, head))
        return R::failure(bytes.error().empty() ? "The file is too short" : bytes.error());
    const std::string_view text(reinterpret_cast<const char*>(head.data()), head.size());
    const auto type = text.substr(8, 4);
    if ((text.starts_with("RIFF") && type == "WAVE") ||
        (text.starts_with("FORM") && (type == "AIFF" || type == "AIFC")))
        return openPcm(bytes);
    if (text.starts_with("fLaC"))
        return openFlac(bytes);
    if (type.starts_with("M4A") || text.substr(4, 4) == "ftyp")
        return R::failure("M4A files are not read");
    if (text.starts_with("ID3") || (head[0] == 0xff && (head[1] & 0xe0) == 0xe0))
        return openMp3(bytes);
    return R::failure("Not a WAV, AIFF, FLAC or MP3 file");
}
} // namespace media
