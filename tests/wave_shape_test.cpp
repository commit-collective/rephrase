// A waveform's columns (gui/render/WaveShape.h): soft edges as tall as the sound, slopes between columns, a line for
// silence, and each side on its own rows.
#include "gui/render/WaveShape.h"

#include <array>
#include <cmath>
#include <cstdio>
#include <vector>

namespace
{
int failures = 0;

#define CHECK(cond)                                                                                                    \
    do                                                                                                                 \
    {                                                                                                                  \
        if (! (cond))                                                                                                  \
        {                                                                                                              \
            std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);                                                \
            ++failures;                                                                                                \
        }                                                                                                              \
    } while (false)

constexpr float kMiddle = 50, kReach = 40;

gui::DrawList listOf(const std::vector<int>& tall, gui::WaveSide side)
{
    gui::DrawList dl;
    dl.wave(10, kMiddle, kReach, side);
    for (const int t : tall)
        dl.waveBar({{static_cast<std::uint8_t>(t), 0, 0}, 255, {}});
    return dl;
}

// How much of each row, from the top one down, `column` covers
std::array<float, 100> rows(const std::vector<int>& tall, std::size_t column, gui::WaveSide side)
{
    const auto dl = listOf(tall, side);
    const auto& c = dl.commands()[0];
    const gui::WaveShape w(c, {});
    const auto e = w.edge(dl.barsOf(c), column, 0);
    std::array<float, 100> out{};
    for (std::size_t y = 0; y < out.size(); ++y)
        if (const float at = static_cast<float>(y) + 0.5f; at > w.top && at < w.bottom)
            out[y] = e.coverage(std::fabs(at - w.middle));
    return out;
}
float sum(const std::array<float, 100>& v)
{
    float s = 0;
    for (const float x : v)
        s += x;
    return s;
}

void heights()
{
    using gui::WaveSide;
    for (const int t : {30, 100, 101, 102, 200, 255})
    {
        const float tall = static_cast<float>(t) * kReach / 255;
        const std::vector<int> flat{t, t, t};
        // A little louder is a little more of a pixel, not a jump to the next
        CHECK(std::fabs(sum(rows(flat, 1, WaveSide::Both)) - 2 * tall) < 0.01f);
        CHECK(std::fabs(sum(rows(flat, 1, WaveSide::Up)) - tall) < 0.01f);
        CHECK(std::fabs(sum(rows(flat, 1, WaveSide::Down)) - tall) < 0.01f);
    }
    const auto both = rows({200, 200}, 0, WaveSide::Both);
    for (std::size_t i = 1; i < 45; ++i)
        CHECK(both[50 - i] == both[50 + i]);
    // Each side stays on its own
    CHECK(rows({255}, 0, WaveSide::Up)[50] == 0 && rows({255}, 0, WaveSide::Up)[49] == 1);
    CHECK(rows({255}, 0, WaveSide::Down)[49] == 0 && rows({255}, 0, WaveSide::Down)[50] == 1);
}

void silence()
{
    for (const auto side : {gui::WaveSide::Both, gui::WaveSide::Up, gui::WaveSide::Down})
        CHECK(std::fabs(sum(rows({0, 0, 0}, 1, side)) - 1) < 0.01f);
}

// A step from one column to the next is a slope over both
void slopes()
{
    const auto low = rows({51, 51, 204, 204}, 1, gui::WaveSide::Up),
               high = rows({51, 51, 204, 204}, 2, gui::WaveSide::Up);
    CHECK(low[30] > 0 && low[30] < 1 && high[25] > 0 && high[25] < 1);
    for (std::size_t y = 0; y < low.size(); ++y)
        CHECK(low[y] <= high[y]);
    // A peak keeps its height
    CHECK(rows({0, 255, 0}, 1, gui::WaveSide::Up)[10] > 0 && rows({0, 255, 0}, 1, gui::WaveSide::Up)[9] == 0);
}

// What a strip of columns is cut to leaves nothing out, whatever is beside it
void strips()
{
    const std::vector<int> tall{0, 255, 0, 0, 80, 10, 0, 200, 0};
    for (const auto side : {gui::WaveSide::Both, gui::WaveSide::Up, gui::WaveSide::Down})
    {
        const auto dl = listOf(tall, side);
        const auto& c = dl.commands()[0];
        const gui::WaveShape w(c, {});
        const auto bars = dl.barsOf(c);
        for (std::size_t from = 0; from < bars.size(); from += 2)
        {
            const std::size_t to = std::min(from + 2, bars.size());
            const float far = w.reachOf(bars, from, to);
            for (std::size_t i = from; i < to; ++i)
                CHECK(w.edge(bars, i, 0).coverage(far) <= 0.0001f);
        }
        CHECK(w.reachOf(bars, 2, 4) > kReach && w.reachOf(bars, 3, 4) < kReach);
    }
}

void columns()
{
    const auto dl = listOf({1, 2, 3, 4}, gui::WaveSide::Both);
    const auto& c = dl.commands()[0];
    CHECK(dl.commands().size() == 1 && c.rect.w == 4);
    const gui::WaveShape one(c, {}), two(c, {2, 0, 0});
    CHECK(one.columnAt(10.5f, 4) == 0 && one.columnAt(13.5f, 4) == 3);
    CHECK(two.columnAt(20.5f, 4) == 0 && two.columnAt(21.5f, 4) == 0 && two.columnAt(27.5f, 4) == 3);
}
} // namespace

int main()
{
    heights();
    silence();
    slopes();
    strips();
    columns();
    if (failures == 0)
        std::printf("wave shape: all passed\n");
    return failures == 0 ? 0 : 1;
}
