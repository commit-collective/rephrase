// The analysis files' reader (link/Analysis.h), on small files built here: a .DAT with a beat grid and a preview, an
// .EXT with both details. Broken and cut files read as nothing, never out of bounds.
#include "link/Analysis.h"

#include <cmath>
#include <cstdio>
#include <string>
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

using Bytes = std::vector<std::uint8_t>;

void put32(Bytes& b, std::uint32_t v)
{
    for (int s = 24; s >= 0; s -= 8)
        b.push_back(static_cast<std::uint8_t>(v >> s));
}
void put16(Bytes& b, std::uint32_t v)
{
    b.push_back(static_cast<std::uint8_t>(v >> 8));
    b.push_back(static_cast<std::uint8_t>(v));
}

// A section: its name, its header's words after the three common ones, its entries.
Bytes tag(const char* name, const std::vector<std::uint32_t>& words, const Bytes& body)
{
    Bytes t(name, name + 4);
    const auto header = static_cast<std::uint32_t>(12 + 4 * words.size());
    put32(t, header);
    put32(t, header + static_cast<std::uint32_t>(body.size()));
    for (const auto w : words)
        put32(t, w);
    t.insert(t.end(), body.begin(), body.end());
    return t;
}

Bytes file(const std::vector<Bytes>& tags)
{
    Bytes f{'P', 'M', 'A', 'I'};
    put32(f, 28);
    put32(f, 0); // its length, below
    f.resize(28);
    for (const auto& t : tags)
        f.insert(f.end(), t.begin(), t.end());
    const auto n = static_cast<std::uint32_t>(f.size());
    for (int i = 0; i < 4; ++i)
        f[8 + static_cast<std::size_t>(i)] = static_cast<std::uint8_t>(n >> (24 - 8 * i));
    return f;
}

// 120 BPM from 100 ms: a beat every 500 ms
Bytes grid(std::uint32_t beats)
{
    Bytes body;
    for (std::uint32_t i = 0; i < beats; ++i)
    {
        put16(body, i % 4 + 1);
        put16(body, 12000);
        put32(body, 100 + 500 * i);
    }
    return tag("PQTZ", {0, 0x80000, beats}, body);
}

Bytes dat()
{
    Bytes preview(400);
    for (std::size_t i = 0; i < preview.size(); ++i)
        preview[i] = static_cast<std::uint8_t>(0xE0 | i % 32); // the whiteness bits are not the height
    return file({tag("PPTH", {}, Bytes(8)), grid(64), tag("PWAV", {400, 0x10000}, preview)});
}

Bytes ext()
{
    Bytes plain, colour;
    for (std::size_t i = 0; i < 1500; ++i) // 10 s
    {
        plain.push_back(static_cast<std::uint8_t>(0xA0 | (i / 150) % 32));
        put16(colour, 0xE003 | 7 << 2);
    }
    return file({tag("PWV5", {2, 1500, 0x960305}, colour), tag("PWV3", {1, 1500, 0x960000}, plain)});
}

void readsBoth()
{
    prolink::TrackWave w;
    CHECK(prolink::readAnalysis(dat(), 200000, w));
    CHECK(w.grid.size() == 64 && w.grid[5].timeMs == 2600 && w.grid[5].barBeat == 2 && w.grid[5].bpm100 == 12000);
    CHECK(! w.detailed && w.columns.size() == 400 && w.columns[33].level == 255 / 31 &&
          std::fabs(w.perSecond - 2.0) < 1e-9);
    CHECK(prolink::readAnalysis(ext(), 200000, w));
    // The colour detail is kept over the plain one, whichever comes first in the file
    CHECK(w.detailed && w.columns.size() == 1500 && w.perSecond == 150 && w.columns[151].level == 7 * 255 / 31);
    CHECK(w.columns[151].low == w.columns[151].level && w.columns[151].mid == 0 && w.columns[151].high == 0);
    CHECK(w.grid.size() == 64); // kept from the .DAT
    // The preview does not replace the detail
    CHECK(prolink::readAnalysis(dat(), 200000, w) && w.detailed && w.columns.size() == 1500);
    // Only the colour detail: its height and bands
    prolink::TrackWave c;
    Bytes colour;
    for (int i = 0; i < 10; ++i)
        put16(colour, i == 4 ? 7 << 10 | 31 << 2 : 7 << 7 | 31 << 2);
    CHECK(prolink::readAnalysis(file({tag("PWV5", {2, 10, 0}, colour)}), 0, c));
    CHECK(c.detailed && c.columns.size() == 10 && c.columns[4] == (base::WaveColumn{255, 0, 255, 0}));
    CHECK(c.columns[3] == (base::WaveColumn{255, 0, 0, 255}));
    // Only the plain one: heights without bands
    prolink::TrackWave p;
    CHECK(prolink::readAnalysis(file({tag("PWV3", {1, 3, 0x960000}, Bytes{0xE7, 0x1F, 0})}), 0, p));
    CHECK(p.detailed && p.columns[0] == (base::WaveColumn{57, 0, 0, 0}) && p.columns[1].level == 255);
}

void refusesBroken()
{
    prolink::TrackWave w;
    CHECK(! prolink::readAnalysis(Bytes{}, 1000, w));
    CHECK(! prolink::readAnalysis(Bytes{'P', 'M', 'A', 'X', 0, 0, 0, 28}, 1000, w));
    // Cut anywhere: false or a part, never past the end
    const Bytes d = dat(), e = ext();
    for (std::size_t cut = 0; cut < d.size(); cut += 7)
    {
        prolink::TrackWave p;
        (void)prolink::readAnalysis(std::span(d).first(cut), 1000, p);
        CHECK(p.grid.size() <= 64 && p.columns.size() <= 400);
    }
    for (std::size_t cut = 0; cut < e.size(); cut += 13)
    {
        prolink::TrackWave p;
        (void)prolink::readAnalysis(std::span(e).first(cut), 1000, p);
        CHECK(p.columns.size() <= 1500);
    }
    // A section claiming more entries than it holds, or than ever needed
    CHECK(! prolink::readAnalysis(file({tag("PWV3", {1, 2000, 0}, Bytes(100))}), 0, w));
    CHECK(! prolink::readAnalysis(file({tag("PWV3", {1, 0xFFFFFFFF, 0}, Bytes(100))}), 0, w));
    CHECK(! prolink::readAnalysis(file({tag("PQTZ", {0, 0, 0x20000000}, Bytes(16))}), 0, w));
    CHECK(! prolink::readAnalysis(file({tag("PWV3", {2, 10, 0}, Bytes(20))}), 0, w)); // wrong entry size
    // A grid whose times go back
    Bytes back;
    put16(back, 1);
    put16(back, 12000);
    put32(back, 900);
    put16(back, 2);
    put16(back, 12000);
    put32(back, 400);
    CHECK(! prolink::readAnalysis(file({tag("PQTZ", {0, 0, 2}, back)}), 0, w));
    // A section shorter than its header
    Bytes bad = file({grid(2)});
    bad[28 + 11] = 8;
    CHECK(! prolink::readAnalysis(bad, 0, w));
}

void places()
{
    prolink::TrackWave w;
    CHECK(prolink::readAnalysis(dat(), 200000, w) && prolink::readAnalysis(ext(), 200000, w));
    // Beat 5 is at 2100 ms. 200 ms after it at +5 %: 210 ms further
    CHECK(std::fabs(prolink::positionMs(w, 5, 200, 5) - 2310) < 1e-6);
    CHECK(prolink::positionMs(w, 0, 0, 0) < 0 && prolink::positionMs(w, 65, 0, 0) < 0);
    // The loudest of a span is kept, outside the track is silent
    prolink::TrackWave plain;
    plain.columns.resize(1500);
    for (std::size_t i = 0; i < 1500; ++i)
        plain.columns[i].level = static_cast<std::uint8_t>(i / 150);
    CHECK(base::loudest(plain.columns, 450, 451).level == 3 && base::loudest(plain.columns, 375, 765).level == 5);
    CHECK(base::loudest(plain.columns, -75, -1).level == 0 && base::loudest(plain.columns, 1500, 1560).level == 0);
}
} // namespace

int main()
{
    readsBoth();
    refusesBroken();
    places();
    if (failures == 0)
        std::printf("analysis: all passed\n");
    return failures == 0 ? 0 : 1;
}
