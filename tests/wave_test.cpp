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
    CHECK(mid.mid > 2 * mid.low && mid.mid > mid.high); // teal, as rekordbox's
    CHECK(high.high > 2 * high.low && high.high > 2 * high.mid);

    const auto a = gui::home::waveInk(low, kPlain), b = gui::home::waveInk(mid, kPlain),
               c = gui::home::waveInk(high, kPlain);
    CHECK(red(a) > green(a) && red(a) > blue(a));
    CHECK(green(b) > red(b) && green(b) > blue(b));
    CHECK(blue(c) > red(c) && blue(c) > green(c));
    // As rekordbox's file has them: a kick is pure red, a hat sky blue, and a quiet column is no darker
    CHECK((gui::home::waveInk({255, 255, 0, 0}, kPlain) & 0xFFFFFF) == 0xFF0000);
    CHECK((gui::home::waveInk({255, 0, 182, 255}, kPlain) & 0xFFFFFF) == 0x00B6FF);
    CHECK((gui::home::waveInk({100, 100, 0, 0}, kPlain) & 0xFFFFFF) == 0xFF0000);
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
    using gui::home::waveBar, gui::home::WaveStyle;
    const base::WaveColumn kick{200, 200, 50, 100}, unknown{200, 0, 0, 0};
    const auto solid = waveBar(kick, WaveStyle::Solid, kPlain), rgb = waveBar(kick, WaveStyle::Rgb, kPlain);
    constexpr std::uint32_t kPlainInk = kPlain & 0xFFFFFF;
    CHECK(solid.inks[0] == kPlainInk && solid.tall[0] == kick.level && solid.tall[1] == 0 && solid.tall[2] == 0);
    CHECK(rgb.inks[0] == (gui::home::waveInk(kick, kPlain) & 0xFFFFFF) && rgb.tall == solid.tall);
    // The lows behind, the mids over them and brown where both are, the highs in front. As tall as in the other styles
    const auto three = waveBar(kick, WaveStyle::ThreeBand, kPlain);
    CHECK(three.tall[0] == kick.level && three.tall[1] == three.tall[2]); // the highs hide the mids
    CHECK(three.tall[2] < kick.level / 2);                                // and leave room for the lows
    CHECK(blue(three.inks[0]) > red(three.inks[0]));
    const auto hat = waveBar({80, 10, 20, 100}, WaveStyle::ThreeBand, kPlain);
    CHECK(hat.tall[2] == 80); // all of a hat is highs
    const auto bass = waveBar({200, 200, 100, 50}, WaveStyle::ThreeBand, kPlain);
    const auto voice = waveBar({200, 100, 200, 50}, WaveStyle::ThreeBand, kPlain);
    CHECK(bass.inks[0] == three.inks[0] && red(voice.inks[0]) > blue(voice.inks[0]));
    CHECK(bass.tall[1] > bass.tall[2] && voice.tall[1] > voice.tall[2]); // where both are
    CHECK(bass.inks[1] == voice.inks[1] && bass.inks[1] != voice.inks[0] && bass.inks[2] == voice.inks[2]);
    // A colour is never taller than the one behind it
    for (int i = 0; i < 6 * 6 * 6; ++i)
    {
        const auto level = [](int k) { return static_cast<std::uint8_t>(k * 50); };
        const auto w = waveBar({250, level(i % 6), level(i / 6 % 6), level(i / 36)}, WaveStyle::ThreeBand, kPlain);
        CHECK(w.tall[0] == 250 && w.tall[1] <= w.tall[0] && w.tall[2] <= w.tall[1]);
    }
    const auto plain = waveBar(unknown, WaveStyle::ThreeBand, kPlain);
    CHECK(plain.inks[0] == kPlainInk && plain.tall[0] == 200 && plain.tall[1] == 0 && plain.tall[2] == 0);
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

// A split take's stems: each its own waveform, the louder of its sides, and the same whatever the turns
void partsOfStems()
{
    constexpr std::size_t kFrames = 1000;
    std::vector<float> stems(8 * kFrames);
    stems[8 * 10 + 1] = -0.5f; // the first stem, at the right
    stems[8 * 999 + 6] = 1.0f; // the last one, at the left
    std::array<std::array<base::WaveColumn, 10>, 4> once{}, turns{};
    std::size_t next = 0;
    std::uint32_t budget = 1u << 20;
    app::readStemParts(stems.data(), kFrames, once, next, budget);
    CHECK(next == 10 && once[0][0].level == base::WaveColumn::scaled(0.5f) && once[3][9].level == 255);
    CHECK(once[0][1].level == 0 && once[1][0].level == 0 && once[3][8].level == 0);
    next = 0;
    int count = 0;
    for (; next < 10 && count < 100; ++count)
    {
        budget = 250;
        app::readStemParts(stems.data(), kFrames, turns, next, budget);
        CHECK(budget == 0);
    }
    CHECK(count == 5 && turns == once);
}

// The stems added up as they are heard: one alone is itself, its level follows its knob, and no sum passes the take
void heardStems()
{
    const auto bass = tone(60, 0.25f), hat = tone(8000, 0.5f);
    const std::size_t frames = bass.size() / 2;
    std::vector<float> stems(8 * frames), whole(2 * frames);
    for (std::size_t f = 0; f < frames; ++f)
        for (std::size_t c = 0; c < 2; ++c)
        {
            stems[8 * f + c] = hat[2 * f + c];
            stems[8 * f + 2 + c] = bass[2 * f + c];
            whole[2 * f + c] = hat[2 * f + c] + bass[2 * f + c];
        }
    std::array<base::WaveColumn, 20> take{}, alone{};
    app::WaveRead a, b;
    std::uint32_t budget = 1u << 20;
    (void)app::readParts(whole.data(), frames, kRate, take, a, budget);
    (void)app::readParts(bass.data(), frames, kRate, alone, b, budget);
    app::StemColumns<20, 4> parts;
    int turns = 0;
    for (; parts.next < 20 && turns < 100; ++turns)
    {
        budget = 20000;
        parts.read(stems.data(), frames, kRate, budget);
    }
    CHECK(turns == 7); // 3 of its parts a turn
    for (std::size_t i = 0; i < 20; ++i)
    {
        CHECK(parts.heard(i, {0, 1, 0, 0}, take[i]) == alone[i]);
        CHECK(parts.heard(i, {0, 0, 1, 1}, take[i]) == base::WaveColumn{});
        const auto half = parts.heard(i, {0, 0.5f, 0, 0}, take[i]), all = parts.heard(i, {1, 1, 1, 1}, take[i]);
        CHECK(std::abs(2 * half.level - alone[i].level) <= 1 && std::abs(2 * half.low - alone[i].low) <= 1);
        CHECK(all.level <= take[i].level && all.level > alone[i].level);
        // Kept within a quieter take, a stem is still in its own colour
        const auto low = parts.heard(i, {0, 1, 0, 0}, {.level = 20});
        CHECK(low.level == 20 && low.low == 20 && low.high <= alone[i].high);
    }
}

// A take's own waveform comes before its stems', and both stay until the pad holds something else
void detailsOfATake()
{
    const auto sound = tone(60, 0.25f), other = tone(60, 0.5f);
    const std::size_t frames = sound.size() / 2;
    std::vector<float> stems(8 * frames);
    for (std::size_t f = 0; f < frames; ++f)
        stems[8 * f] = stems[8 * f + 1] = sound[2 * f];
    app::TakeDetail<20, 4> d;
    std::uint32_t budget = static_cast<std::uint32_t>(frames / 2);
    d.of(7, stems.data());
    d.read(sound.data(), frames, kRate, budget);
    CHECK(d.at.next == 10 && d.stems.next == 0);
    budget = 1u << 24;
    d.read(sound.data(), frames, kRate, budget);
    CHECK(d.at.next == 20 && d.stems.next == 20);
    const auto level = d.whole[10].level;
    d.of(7, stems.data());
    CHECK(d.at.next == 20 && d.stems.next == 20);
    d.of(7, nullptr); // its stems went: the take is still itself
    CHECK(d.at.next == 20 && d.stems.next == 0);
    d.of(8, nullptr);
    CHECK(d.at.next == 0);
    d.read(other.data(), frames, kRate, budget);
    CHECK(d.at.next == 20 && d.whole[10].level > level && d.stems.next == 0);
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
    partsOfStems();
    heardStems();
    detailsOfATake();
    if (failures == 0)
        std::printf("wave test: ok\n");
    return failures == 0 ? 0 : 1;
}
