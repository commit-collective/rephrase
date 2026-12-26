// The waveforms: the splitter puts a tone in its band, a take reads the same in one go or in turns, and a column gets
// the colour of the band that leads.
#include "app/TakeWave.h"
#include "gui/screens/home/WaveInk.h"

#include <array>
#include <cmath>
#include <cstdio>
#include <vector>

namespace
{
int failures = 0;
#define CHECK(x)                                                                                                       \
    do                                                                                                                 \
    {                                                                                                                  \
        if (! (x))                                                                                                     \
        {                                                                                                              \
            std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #x);                                                   \
            ++failures;                                                                                                \
        }                                                                                                              \
    } while (0)

constexpr double kRate = 44100;
constexpr std::uint32_t kPlain = 0xFF112233;

// A second of a tone, stereo
std::vector<float> tone(double hz, float level = 0.5f)
{
    std::vector<float> x(2 * static_cast<std::size_t>(kRate));
    for (std::size_t i = 0; i < x.size(); ++i)
        x[i] = level * static_cast<float>(std::sin(2 * M_PI * hz * static_cast<double>(i / 2) / kRate));
    return x;
}

base::WaveColumn columnOf(const std::vector<float>& x)
{
    engine::WaveSplitter split(kRate);
    for (std::size_t i = 0; i < x.size(); i += 2)
    {
        if (i == x.size() / 2) // the filters have settled
            (void)split.take();
        split.add(x[i], x[i + 1]);
    }
    return split.take();
}

int red(std::uint32_t c)
{
    return static_cast<int>(c >> 16 & 0xFF);
}
int green(std::uint32_t c)
{
    return static_cast<int>(c >> 8 & 0xFF);
}
int blue(std::uint32_t c)
{
    return static_cast<int>(c & 0xFF);
}

void bands()
{
    const auto low = columnOf(tone(50)), mid = columnOf(tone(800)), high = columnOf(tone(9000));
    CHECK(low.level >= 127 && low.level <= 128 && high.level >= 125 && high.level <= 128);
    CHECK(low.low > 2 * low.mid && low.low > 2 * low.high);
    CHECK(mid.mid > 2 * mid.low && mid.mid > 2 * mid.high);
    CHECK(high.high > 2 * high.low && high.high > 2 * high.mid);

    const auto a = gui::home::waveInk(low, kPlain), b = gui::home::waveInk(mid, kPlain),
               c = gui::home::waveInk(high, kPlain);
    CHECK(red(a) > green(a) && red(a) > blue(a));
    CHECK(green(b) > red(b) && green(b) > blue(b));
    CHECK(blue(c) > red(c) && blue(c) > green(c));
    // No bands: the plain colour
    CHECK(gui::home::waveInk({200, 0, 0, 0}, kPlain) == kPlain);

    // The two sides out of phase cancel in the bands, never in the height
    engine::WaveSplitter split(kRate);
    split.add(1.0f, -1.0f);
    const auto c2 = split.take();
    CHECK(c2.level == 255 && c2.low == 0 && split.take() == base::WaveColumn{});
}

void styles()
{
    using gui::home::waveLayers, gui::home::WaveStyle;
    const base::WaveColumn kick{200, 200, 50, 100}, unknown{200, 0, 0, 0};
    const auto solid = waveLayers(kick, WaveStyle::Solid, kPlain), rgb = waveLayers(kick, WaveStyle::Rgb, kPlain);
    CHECK(solid.count == 1 && solid.layers[0].ink == kPlain && solid.layers[0].height == kick.loudness());
    CHECK(rgb.count == 1 && rgb.layers[0].ink == gui::home::waveInk(kick, kPlain));
    // The lows behind, the mids over them and brown where both are, the highs in front. As tall as in the other styles
    const auto three = waveLayers(kick, WaveStyle::ThreeBand, kPlain);
    const auto hat = waveLayers({80, 10, 20, 40}, WaveStyle::ThreeBand, kPlain);
    CHECK(three.count == 2 && three.layers[0].height == kick.loudness()); // the highs hide the mids
    CHECK(three.layers[1].height < kick.loudness() / 2);                  // and leave room for the lows
    CHECK(blue(three.layers[0].ink) > red(three.layers[0].ink));
    CHECK(hat.count == 1 && hat.layers[0].ink == three.layers[1].ink); // all of a hat is highs
    const auto bass = waveLayers({200, 200, 100, 50}, WaveStyle::ThreeBand, kPlain);
    const auto voice = waveLayers({200, 100, 200, 50}, WaveStyle::ThreeBand, kPlain);
    CHECK(bass.count == 3 && voice.count == 3 && bass.layers[0].ink == three.layers[0].ink);
    CHECK(red(voice.layers[0].ink) > blue(voice.layers[0].ink));
    CHECK(bass.layers[1].ink == voice.layers[1].ink && bass.layers[1].ink != voice.layers[0].ink); // where both are
    CHECK(bass.layers[2].ink == hat.layers[0].ink && voice.layers[2].ink == hat.layers[0].ink);
    // Blue is never under another colour
    for (int i = 0; i < 6 * 6 * 6; ++i)
    {
        const auto level = [](int k) { return static_cast<std::uint8_t>(k * 50); };
        const auto w = waveLayers({250, level(i % 6), level(i / 6 % 6), level(i / 36)}, WaveStyle::ThreeBand, kPlain);
        for (std::size_t k = 1; k < w.count; ++k)
            CHECK(w.layers[k].ink != bass.layers[0].ink && w.layers[k].height <= w.layers[k - 1].height);
    }
    CHECK(waveLayers(unknown, WaveStyle::ThreeBand, kPlain).layers[0].ink == kPlain);
    CHECK(waveLayers(unknown, WaveStyle::ThreeBand, kPlain).count == 1);
}

void takesInTurns()
{
    auto x = tone(120, 0.7f);
    x[2 * 30000] = 0.9f;
    const std::size_t frames = x.size() / 2;
    std::array<base::WaveColumn, 384> once{}, turns{};
    app::WaveRead a, b;
    std::uint32_t budget = 1u << 30;
    CHECK(std::fabs(app::readParts(x.data(), frames, kRate, once, a, budget) - 0.9f) < 1e-6f);
    CHECK(a.next == once.size());
    float peak = 0;
    int count = 0;
    for (; b.next < turns.size() && count < 1000; ++count)
    {
        budget = 1000;
        peak = std::max(peak, app::readParts(x.data(), frames, kRate, turns, b, budget));
    }
    CHECK(count > 10 && turns == once && std::fabs(peak - 0.9f) < 1e-6f);
    // Read again from the start, the filters start afresh
    a.next = 0;
    budget = 1u << 30;
    (void)app::readParts(x.data(), frames, kRate, turns, a, budget);
    CHECK(turns == once);
}

void partsOfATake()
{
    std::array<base::WaveColumn, 8> w{};
    w[3].level = 100;
    w[7].level = 50;
    using gui::home::takePart;
    CHECK(takePart(w, 0, 1).level == 100);
    // A column to a pixel: a peak keeps its height, the ones beside it go halfway up, the next ones stay
    CHECK(takePart(w, 0.375f, 0.5f).level == 100 && takePart(w, 0.125f, 0.25f).level == 0);
    CHECK(takePart(w, 0.25f, 0.375f).level == 50 && takePart(w, 0.5f, 0.625f).level == 50);
    // Four pixels to a column: no step is a block
    int last = 0;
    for (int px = 4; px < 14; ++px)
    {
        const int level = takePart(w, static_cast<float>(px) / 32, static_cast<float>(px + 1) / 32).level;
        CHECK(level >= last && level - last <= 15);
        last = level;
    }
    CHECK(last > 90);
    CHECK(takePart(w, 1, 1.125f).level == 50 && takePart(w, 1.5f, 1.625f).level == 50); // never past the end
}
} // namespace

int main()
{
    bands();
    styles();
    takesInTurns();
    partsOfATake();
    if (failures == 0)
        std::printf("wave test: ok\n");
    return failures == 0 ? 0 : 1;
}
