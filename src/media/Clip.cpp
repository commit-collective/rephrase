#include "media/Clip.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <numbers>
#include <vector>

namespace media
{
namespace
{
// The match of a waveform with the audio: peaks `kFine` to a column, moved one at a time
constexpr int kFine = 6;
constexpr double kMatchSeconds = 10;
constexpr double kEarliestMs = -20, kLatestMs = 100;
constexpr double kGoodMatch = 0.6; // a right one is 0.87 and up, a wrong one near 0
// The places met in real files, in frames: nothing left out, the information frame, and that frame with the encoder's
// and the decoder's delay. A match this near to one of them is it.
constexpr std::array<double, 3> kUsualStarts = {0, 1152, 2257};
constexpr double kNearMs = 2.5;

// The resampler: a windowed sinc, `kHalf` samples each way at the lower of the two rates
constexpr int kHalf = 24, kPhases = 512;

double correlation(std::span<const float> a, std::span<const float> b)
{
    double sa = 0, sb = 0, saa = 0, sbb = 0, sab = 0;
    for (std::size_t i = 0; i < a.size(); ++i)
    {
        const auto x = static_cast<double>(a[i]), y = static_cast<double>(b[i]);
        sa += x, sb += y, saa += x * x, sbb += y * y, sab += x * y;
    }
    const auto n = static_cast<double>(a.size());
    const double va = n * saa - sa * sa, vb = n * sbb - sb * sb;
    return va > 0 && vb > 0 ? (n * sab - sa * sb) / std::sqrt(va * vb) : 0;
}

// The filter's value `x` of its half widths from its middle
double window(double x) noexcept
{
    const double u = std::clamp(x, -1.0, 1.0) * std::numbers::pi; // Blackman
    return 0.42 + 0.5 * std::cos(u) + 0.08 * std::cos(2 * u);
}

bool resample(TrackFile& file, double from, double step, float gain, std::span<float> stereo)
{
    const double wide = std::max(1.0, step); // a higher rate is cut down to what the lower one can carry
    const int half = static_cast<int>(std::ceil(kHalf * wide)), taps = 2 * half;
    const double cutoff = 0.94 / wide;
    // For each phase between two samples, and one more to go between the phases
    std::vector<float> table(static_cast<std::size_t>((kPhases + 1) * taps));
    for (int p = 0; p <= kPhases; ++p)
    {
        double sum = 0;
        float* row = &table[static_cast<std::size_t>(p * taps)];
        const auto value = [&](int t)
        {
            const double x = t - half + 1 - static_cast<double>(p) / kPhases, a = std::numbers::pi * cutoff * x;
            return (std::fabs(a) < 1e-9 ? 1.0 : std::sin(a) / a) * window(x / half);
        };
        for (int t = 0; t < taps; ++t)
            sum += value(t);
        for (int t = 0; t < taps; ++t)
            row[t] = static_cast<float>(value(t) / sum);
    }
    const std::size_t frames = stereo.size() / 2;
    const auto first = static_cast<std::int64_t>(std::floor(from)) - half + 1;
    const auto count =
        static_cast<std::size_t>(std::ceil(static_cast<double>(frames) * step)) + static_cast<std::size_t>(taps) + 2;
    std::vector<float> in(2 * count);
    if (! file.read(first, count, in.data()))
        return false;
    for (std::size_t i = 0; i < frames; ++i)
    {
        const double at = from + static_cast<double>(i) * step, whole = std::floor(at);
        const double phase = (at - whole) * kPhases;
        const int p = std::min(static_cast<int>(phase), kPhases - 1);
        const auto share = static_cast<float>(phase - p);
        const float* a = &table[static_cast<std::size_t>(p * taps)];
        const float* b = a + taps;
        const float* x = &in[2 * static_cast<std::size_t>(static_cast<std::int64_t>(whole) - half + 1 - first)];
        float left = 0, right = 0;
        for (int t = 0; t < taps; ++t)
        {
            const float w = a[t] + (b[t] - a[t]) * share;
            left += x[2 * t] * w;
            right += x[2 * t + 1] * w;
        }
        stereo[2 * i] = left * gain;
        stereo[2 * i + 1] = right * gain;
    }
    return true;
}
} // namespace

double findStart(TrackFile& file, std::span<const base::WaveColumn> columns, double perSecond, double aroundMs)
{
    if (file.kind() != TrackFile::Kind::Mp3 || perSecond <= 0)
        return 0;
    const auto want = static_cast<std::size_t>(kMatchSeconds * perSecond);
    if (columns.size() < want)
        return 0;
    const double middle = std::max(0.0, aroundMs / 1000 * perSecond);
    const std::size_t first = std::min(
        static_cast<std::size_t>(middle) - std::min(static_cast<std::size_t>(middle), want / 2), columns.size() - want);
    // Both as how much each column rises over the one before: the hits, whatever the loudness
    std::vector<float> drawn(want - 1);
    for (std::size_t i = 0; i + 1 < want; ++i)
        drawn[i] = columns[first + i + 1].loudness() - columns[first + i].loudness();
    const double fine = perSecond * kFine, hop = file.rate() / fine;
    const int early = static_cast<int>(std::floor(kEarliestMs / 1000 * fine));
    const int late = static_cast<int>(std::ceil(kLatestMs / 1000 * fine));
    const std::size_t peaks = want * kFine + static_cast<std::size_t>(late - early);
    const auto from =
        static_cast<std::int64_t>(std::floor((static_cast<double>(first) * kFine + static_cast<double>(early)) * hop));
    std::vector<float> audio(2 * (static_cast<std::size_t>(static_cast<double>(peaks) * hop) + 2));
    if (! file.read(from, audio.size() / 2, audio.data()))
        return -1;
    std::vector<float> peak(peaks);
    for (std::size_t i = 0; i < peaks; ++i)
        for (auto s = static_cast<std::size_t>(static_cast<double>(i) * hop),
                  end = static_cast<std::size_t>(static_cast<double>(i + 1) * hop);
             s < end; ++s)
            peak[i] = std::max({peak[i], std::fabs(audio[2 * s]), std::fabs(audio[2 * s + 1])});
    std::vector<float> heard(want), rise(want - 1);
    double best = kGoodMatch;
    int found = 0;
    for (int lag = 0; lag <= late - early; ++lag)
    {
        for (std::size_t i = 0; i < want; ++i)
        {
            const auto p = peak.begin() + static_cast<std::ptrdiff_t>(i * kFine) + lag;
            heard[i] = *std::max_element(p, p + kFine);
        }
        for (std::size_t i = 0; i + 1 < want; ++i)
            rise[i] = heard[i + 1] - heard[i];
        if (const double r = correlation(rise, drawn); r > best)
        {
            best = r;
            found = lag + early;
        }
    }
    const double start = found * hop, near = kNearMs / 1000 * file.rate();
    for (const double usual : kUsualStarts)
        if (std::fabs(start - usual) <= near)
            return usual;
    return std::max(0.0, start);
}

bool cut(TrackFile& file, double from, double rate, float gain, std::span<float> stereo)
{
    const double step = file.rate() / rate;
    if (std::fabs(step - 1) > 1e-9)
        return resample(file, from, step, gain, stereo);
    if (! file.read(std::llround(from), stereo.size() / 2, stereo.data()))
        return false;
    for (float& s : stereo)
        s *= gain;
    return true;
}
} // namespace media
