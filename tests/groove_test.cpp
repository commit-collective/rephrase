// Regroove's rules: what each slice of a take plays (engine/Groove.h)
#include "engine/Groove.h"

#include <cstdio>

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
    } while (false)

using engine::Groove;
using engine::SliceStep;

int changed(const Groove& g, int slices, int perBeat)
{
    int n = 0;
    for (int i = 0; i < slices; ++i)
        n += engine::sliceStep(g, i, slices, perBeat) != SliceStep{i} ? 1 : 0;
    return n;
}

void rowsAreRadios()
{
    Groove g;
    CHECK(! g.on());
    g = engine::toggled(g, 2, 3);
    g = engine::toggled(g, 1, 1);
    CHECK(g.on() && g.pick[2] == 3 && g.pick[1] == 1 && g.pick[0] == 0);
    g = engine::toggled(g, 2, 4); // another of its row takes over
    CHECK(g.pick[2] == 4 && g.pick[1] == 1);
    g = engine::toggled(g, 2, 4); // pressed again: off
    CHECK(g.pick[2] == 0 && g.pick[1] == 1);
}

void everyPickChangesSomething()
{
    for (int row = 0; row < engine::kGrooveRows; ++row)
        for (const int slices : {2, 3, 8, 16, 33, 256})
            for (int version = 0; version < 50; ++version)
            {
                int last = 0;
                for (int pick = 1; pick <= engine::kGroovePicks; ++pick)
                {
                    Groove g = engine::toggled({}, row, pick);
                    g.version[static_cast<std::size_t>(row)] = static_cast<std::uint16_t>(version);
                    const int n = changed(g, slices, 4);
                    CHECK(n >= 1 && n >= last); // and a wilder one no less
                    last = n;
                    CHECK(engine::sliceStep(g, 0, slices, 4) == SliceStep{0}); // the one stays
                }
            }
}

void stepsStayInTheTake()
{
    for (int version = 0; version < 200; ++version)
        for (const int slices : {1, 2, 5, 16, 37})
            for (const int perBeat : {1, 2, 4})
            {
                Groove g{{4, 4, 4, 4}, {}};
                g.version.fill(static_cast<std::uint16_t>(version));
                for (int i = 0; i < slices; ++i)
                {
                    const SliceStep s = engine::sliceStep(g, i, slices, perBeat);
                    CHECK(s.from >= 0 && s.from < slices);
                    CHECK(s.parts == 1 || s.parts == 2 || s.parts == 4 || s.parts == 8);
                }
            }
}

void gentleShufflesKeepThePlace()
{
    for (int pick = 1; pick <= 2; ++pick)
        for (int i = 0; i < 16; ++i)
            CHECK(engine::sliceStep(engine::toggled({}, 0, pick), i, 16, 4).from % 4 == i % 4);
}

void wildShufflesLoseNothing()
{
    for (int pick = 3; pick <= 4; ++pick)
        for (const int slices : {4, 8, 16, 32})
            for (int version = 0; version < 50; ++version)
            {
                Groove g = engine::toggled({}, 0, pick);
                g.version[0] = static_cast<std::uint16_t>(version);
                std::uint64_t heard = 0;
                for (int i = 0; i < slices; ++i)
                    heard |= std::uint64_t{1} << engine::sliceStep(g, i, slices, 4).from;
                CHECK(heard == (std::uint64_t{1} << slices) - 1); // every slice once
            }
}

void rowsAreTheirOwn()
{
    // A row on or evolved leaves what the others do
    const Groove space = engine::toggled({}, 2, 3), both = engine::toggled(space, 1, 2);
    for (int i = 0; i < 16; ++i)
        CHECK(engine::sliceStep(space, i, 16, 4).silent == engine::sliceStep(both, i, 16, 4).silent);
    const Groove next = engine::evolved(space);
    CHECK(next.version[2] == 1 && next.version[0] == 0 && next.version[1] == 0 && next.version[3] == 0);
    bool differs = false;
    for (int i = 0; i < 16; ++i)
        differs = differs || engine::sliceStep(space, i, 16, 4).silent != engine::sliceStep(next, i, 16, 4).silent;
    CHECK(differs);
}

// The rules as released: a saved take must sound the same with every later version. Never change the number.
void savedGroovesHold()
{
    std::uint32_t sum = 0;
    for (int version = 0; version < 8; ++version)
        for (int pick = 1; pick <= engine::kGroovePicks; ++pick)
            for (int i = 0; i < 40; ++i)
            {
                Groove g;
                g.pick.fill(static_cast<std::uint8_t>(pick));
                g.version.fill(static_cast<std::uint16_t>(version));
                const SliceStep s = engine::sliceStep(g, i, 40, 4);
                sum = sum * 31 +
                      static_cast<std::uint32_t>(s.from * 64 + s.parts * 4 + (s.silent ? 2 : 0) + (s.back ? 1 : 0));
            }
    CHECK(sum == 0xbfdcbb68u);
}
} // namespace

int main()
{
    rowsAreRadios();
    everyPickChangesSomething();
    stepsStayInTheTake();
    gentleShufflesKeepThePlace();
    wildShufflesLoseNothing();
    rowsAreTheirOwn();
    savedGroovesHold();
    std::printf(failures == 0 ? "groove: ok\n" : "groove: %d failed\n", failures);
    return failures == 0 ? 0 : 1;
}
