// The parts of track files, on made-up files: WAV and AIFF of every size of sample, the frames of an MP3, the
// place where a track's time starts, and the change of rate.
#include "media/Clip.h"
#include "media/TrackFile.h"

#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <numbers>
#include <string>
#include <vector>

using media::ByteSource;
using media::TrackFile;

namespace
{
using Bytes = std::vector<std::uint8_t>;

void put(Bytes& to, std::uint64_t value, int bytes, bool big)
{
    for (int i = 0; i < bytes; ++i)
        to.push_back(static_cast<std::uint8_t>(value >> 8 * (big ? bytes - 1 - i : i)));
}
void put(Bytes& to, const char* text)
{
    for (; *text != 0; ++text)
        to.push_back(static_cast<std::uint8_t>(*text));
}

ByteSource sourceOf(const Bytes& file, int* reads = nullptr)
{
    return ByteSource(file.size(),
                      [&file, reads](std::uint64_t at, std::size_t count)
                      {
                          if (reads != nullptr)
                              ++*reads;
                          assert(at + count <= file.size());
                          const auto from = file.begin() + static_cast<std::ptrdiff_t>(at);
                          return base::Result<Bytes>(Bytes(from, from + static_cast<std::ptrdiff_t>(count)));
                      });
}

// The sound of the made-up files at frame i, the right side half as loud
double sine(std::int64_t i, double rate, double hz = 441)
{
    return 0.5 * std::sin(2 * std::numbers::pi * hz * static_cast<double>(i) / rate);
}

Bytes pcm(bool aiff, int bits, int channels, int rate, int frames)
{
    Bytes data;
    for (int i = 0; i < frames; ++i)
        for (int ch = 0; ch < channels; ++ch)
        {
            const double v = sine(i, rate) * (ch == 0 ? 1 : 0.5) * std::ldexp(1.0, bits - 1);
            put(data, static_cast<std::uint64_t>(std::llround(v)), bits / 8, aiff);
        }
    Bytes f;
    const auto size = [&](std::size_t n) { put(f, n, 4, aiff); };
    put(f, aiff ? "FORM" : "RIFF");
    size(data.size() + 46);
    put(f, aiff ? "AIFF" : "WAVE");
    if (aiff)
    {
        put(f, "COMM");
        size(18);
        put(f, static_cast<std::uint64_t>(channels), 2, true);
        put(f, static_cast<std::uint64_t>(frames), 4, true);
        put(f, static_cast<std::uint64_t>(bits), 2, true);
        const int power = std::ilogb(rate); // an 80-bit float
        put(f, static_cast<std::uint64_t>(16383 + power), 2, true);
        put(f, static_cast<std::uint64_t>(rate) << (63 - power), 8, true);
        put(f, "SSND");
        size(data.size() + 8);
        put(f, 0, 8, true);
    }
    else
    {
        put(f, "fmt ");
        size(16);
        put(f, 1, 2, false);
        put(f, static_cast<std::uint64_t>(channels), 2, false);
        put(f, static_cast<std::uint64_t>(rate), 4, false);
        put(f, static_cast<std::uint64_t>(rate * channels * bits / 8), 4, false);
        put(f, static_cast<std::uint64_t>(channels * bits / 8), 2, false);
        put(f, static_cast<std::uint64_t>(bits), 2, false);
        put(f, "data");
        size(data.size());
    }
    f.insert(f.end(), data.begin(), data.end());
    return f;
}

void testPcm()
{
    for (const bool aiff : {false, true})
        for (const int bits : {16, 24})
            for (const int channels : {1, 2})
            {
                const Bytes f = pcm(aiff, bits, channels, 44100, 5000);
                auto bytes = sourceOf(f);
                auto file = TrackFile::open(bytes);
                assert(file && file.value()->rate() == 44100);
                assert(file.value()->kind() == (aiff ? TrackFile::Kind::Aiff : TrackFile::Kind::Wav));
                std::vector<float> out(2 * 200);
                assert(file.value()->read(-50, 200, out.data())); // silence before the start
                assert(out[2 * 49] == 0 && out[2 * 50 + 1] == 0);
                for (int i = 0; i < 150; ++i)
                {
                    const auto at = static_cast<std::size_t>(2 * (i + 50));
                    assert(std::fabs(static_cast<double>(out[at]) - sine(i, 44100)) < 1e-4);
                    assert(std::fabs(static_cast<double>(out[at + 1]) - sine(i, 44100) * (channels > 1 ? 0.5 : 1)) <
                           1e-4);
                }
                assert(file.value()->read(4950, 200, out.data())); // and after the end
                assert(std::fabs(static_cast<double>(out[2 * 49]) - sine(4999, 44100)) < 1e-4 && out[2 * 50] == 0);
            }
}

// A part in the middle reads that part, and the same part again reads nothing
void testReads()
{
    const Bytes f = pcm(false, 16, 2, 44100, 1000000);
    int reads = 0;
    auto bytes = sourceOf(f, &reads);
    auto file = TrackFile::open(bytes);
    assert(file);
    std::vector<float> out(2 * 44100);
    assert(file.value()->read(500000, 44100, out.data()));
    assert(bytes.fetched() < 500000);
    const int before = reads;
    assert(file.value()->read(500000, 44100, out.data()) && reads == before);
}

// A file that stops, one of nonsense, and a reader that fails
void testBroken()
{
    Bytes f = pcm(false, 16, 2, 44100, 1000);
    for (const std::size_t n : {std::size_t{0}, std::size_t{8}, std::size_t{20}, std::size_t{40}})
    {
        const Bytes part(f.begin(), f.begin() + static_cast<std::ptrdiff_t>(n));
        auto bytes = sourceOf(part);
        assert(! TrackFile::open(bytes));
    }
    const Bytes noise(5000, 0x5a);
    auto bytes = sourceOf(noise);
    assert(! TrackFile::open(bytes));
    ByteSource gone(1000, [](std::uint64_t, std::size_t) { return base::Result<Bytes>::failure("The stick is gone"); });
    const auto r = TrackFile::open(gone);
    assert(! r && r.error().message == "The stick is gone");
}

// Silent MPEG-1 layer III frames: `kbps` for each
Bytes mp3(const std::vector<int>& kbps)
{
    Bytes f;
    put(f, "ID3");
    put(f, 3, 2, false);
    put(f, 0, 1, false);
    put(f, 100, 4, true);
    f.resize(110);
    int extra = 0; // of a byte, in 441ths
    for (const int k : kbps)
    {
        const int index = k == 64 ? 5 : k == 128 ? 9 : 11; // 192
        const int size = 144000 * k;
        extra += size % 44100;
        const bool padded = extra >= 44100;
        if (padded)
            extra -= 44100;
        const std::size_t end = f.size() + static_cast<std::size_t>(size / 44100) + (padded ? 1 : 0);
        put(f, 0xff, 1, true);
        put(f, 0xfb, 1, true);
        put(f, static_cast<std::uint64_t>(index << 4 | (padded ? 2 : 0)), 1, true);
        put(f, 0, 1, true);
        f.resize(end);
    }
    return f;
}

void testMp3Frames()
{
    std::vector<int> one(4000, 128), front = one, varied;
    front[0] = 64; // an information frame
    for (int i = 0; i < 4000; ++i)
        varied.push_back(i % 3 == 0 ? 64 : i % 3 == 1 ? 128 : 192);
    for (const auto* kbps : {&one, &front, &varied})
    {
        const Bytes f = mp3(*kbps);
        auto bytes = sourceOf(f);
        auto file = TrackFile::open(bytes);
        assert(file && file.value()->kind() == TrackFile::Kind::Mp3 && file.value()->rate() == 44100);
        std::vector<float> out(2 * 1152 * 4, 1.0f);
        for (const std::int64_t frame : {0, 1, 2000, 3990, 3999, 5000})
            assert(file.value()->read(frame * 1152 - 100, out.size() / 2, out.data()));
        // Only one with more than one bitrate is read whole
        assert((bytes.fetched() >= f.size()) == (kbps == &varied));
    }
}

// An MP3 whose sound is known, without an MP3 to decode
class Hits final : public TrackFile
{
public:
    explicit Hits(Kind kind, std::int64_t start) : TrackFile(kind, 44100), start_(start) {}
    bool read(std::int64_t from, std::size_t frames, float* stereo) override
    {
        for (std::size_t i = 0; i < frames; ++i)
            stereo[2 * i] = stereo[2 * i + 1] = at(from + static_cast<std::int64_t>(i) - start_);
        return true;
    }
    // A hit every half second and a softer one at uneven places, each dying away
    static float at(std::int64_t t)
    {
        if (t < 0)
            return 0;
        const auto fall = [](std::int64_t since) { return std::exp(-static_cast<double>(since) / 3000); };
        const double v = fall(t % 22050) + 0.5 * fall(t % 17011);
        return static_cast<float>(0.6 * v * std::sin(static_cast<double>(t) * 0.3));
    }

private:
    std::int64_t start_;
};

void testStart()
{
    std::vector<base::WaveColumn> columns(150 * 60);
    for (std::size_t c = 0; c < columns.size(); ++c)
    {
        float peak = 0;
        for (int i = 0; i < 294; ++i)
            peak = std::max(peak, std::fabs(Hits::at(static_cast<std::int64_t>(c) * 294 + i)));
        columns[c].level = static_cast<std::uint8_t>(static_cast<int>(peak * 31) * 8); // as coarse as rekordbox's
    }
    for (const std::int64_t start : {0, 1152, 2257})
        for (const double around : {0.0, 30000.0, 59900.0})
        {
            Hits file(TrackFile::Kind::Mp3, start);
            assert(media::findStart(file, columns, 150, around) == static_cast<double>(start));
        }
    Hits odd(TrackFile::Kind::Mp3, 1700);
    assert(std::fabs(media::findStart(odd, columns, 150, 30000) - 1700) < 60);
    Hits wav(TrackFile::Kind::Wav, 1700); // these start where they start
    assert(media::findStart(wav, columns, 150, 30000) == 0);
    Hits other(TrackFile::Kind::Mp3, 9000); // too far to be right
    assert(media::findStart(other, columns, 150, 30000) == 0);
    assert(media::findStart(odd, {}, 0, 30000) == 0);
}

void testRate()
{
    for (const int rate : {44100, 48000, 96000, 32000})
    {
        const Bytes f = pcm(false, 24, 2, rate, rate);
        auto bytes = sourceOf(f);
        auto file = TrackFile::open(bytes);
        assert(file);
        std::vector<float> out(2 * 20000);
        assert(media::cut(*file.value(), rate / 4.0, 44100, 0.5f, out));
        double worst = 0;
        for (int i = 0; i < 20000; ++i)
            worst = std::max(worst, std::fabs(static_cast<double>(out[static_cast<std::size_t>(2 * i)]) -
                                              0.5 * sine(11025 + i, 44100)));
        std::printf("  %d to 44100: off by %.6f\n", rate, worst);
        assert(worst < 2e-4);
    }
}
} // namespace

int main()
{
    testPcm();
    testReads();
    testBroken();
    testMp3Frames();
    testStart();
    testRate();
    std::puts("media: ok");
}
