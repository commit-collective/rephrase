// Regroove's rules: what each slice of a take plays (engine/Groove.h)
#include "engine/Groove.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <set>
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

// A pattern as it reads: the slices that play, each row on its own
std::vector<int> from(const Groove& g, int slices, int perBeat)
{
    std::vector<int> v;
    for (int i = 0; i < slices; ++i)
        v.push_back(engine::sliceStep(g, i, slices, perBeat).from);
    return v;
}

void tablesReadWell()
{
    for (int size = 0; size < engine::groove::kSizes; ++size)
    {
        const std::size_t n = std::size_t{1} << size;
        CHECK(std::strlen(engine::groove::kDisturbed[size]) == n - 1);
        std::set<char> reached(engine::groove::kDisturbed[size], engine::groove::kDisturbed[size] + n - 1);
        CHECK(reached.size() == n - 1 && reached.count('0') == 0);
        for (int row = 0; row < engine::kGrooveRows; ++row)
            for (const auto& p : engine::groove::kPatterns[size][row])
            {
                CHECK(std::strlen(p.order) >= n && std::strlen(p.how) >= n);
                for (std::size_t i = 0; i < n; ++i)
                {
                    const int from = engine::groove::digit(p.order[i]);
                    CHECK(from >= 0 && from < static_cast<int>(n));
                    CHECK(std::strchr(row == 1   ? "1248"
                                      : row == 2 ? ".<"
                                      : row == 3 ? ".-"
                                                 : ".",
                                      p.how[i]) != nullptr);
                }
            }
    }
}

void everyPickChangesSomething()
{
    for (int row = 0; row < engine::kGrooveRows; ++row)
        for (const int perBeat : {1, 2, 4})
            for (const int slices : {2, 3, 4, 6, 8, 16, 33, 256})
            {
                int subtle = 0;
                for (int pick = 1; pick <= engine::kGroovePicks; ++pick)
                {
                    const Groove g = engine::toggled({}, row, pick);
                    const int n = changed(g, slices, perBeat);
                    subtle = pick == 1 ? n : subtle;
                    CHECK(n >= 1 && (pick < engine::kGroovePicks || n >= subtle));
                    CHECK(engine::sliceStep(g, 0, slices, perBeat) == SliceStep{0}); // the one stays
                }
            }
    // A round of one slice: nothing to trade or drop
    CHECK(changed({{4, 0, 0, 4}, 15}, 1, 4) == 0 && changed({{0, 1, 0, 0}, 0}, 1, 4) == 1);
}

void picksOfABarDiffer()
{
    for (int row = 0; row < engine::kGrooveRows; ++row)
        for (const int perBeat : {1, 2, 4})
            for (int a = 1; a <= engine::kGroovePicks; ++a)
                for (int b = 1; b < a; ++b)
                {
                    bool differ = false;
                    for (int i = 0; i < 4 * perBeat; ++i)
                        differ = differ || engine::sliceStep(engine::toggled({}, row, a), i, 4 * perBeat, perBeat) !=
                                               engine::sliceStep(engine::toggled({}, row, b), i, 4 * perBeat, perBeat);
                    CHECK(differ);
                }
}

void stepsStayInTheTake()
{
    for (int disturb = 0; disturb <= engine::kDisturbMax; ++disturb)
        for (const int slices : {1, 2, 3, 5, 16, 37})
            for (const int perBeat : {1, 2, 4})
                for (std::uint8_t pick = 1; pick <= engine::kGroovePicks; ++pick)
                    for (int i = 0; i < slices; ++i)
                    {
                        const Groove g{{pick, pick, pick, pick}, static_cast<std::uint8_t>(disturb)};
                        const SliceStep s = engine::sliceStep(g, i, slices, perBeat);
                        CHECK(s.from >= 0 && s.from < slices);
                        CHECK(s.parts == 1 || s.parts == 2 || s.parts == 4 || s.parts == 8);
                    }
}

void everyBarIsTheSame()
{
    const Groove g{{3, 2, 1, 4}, 5};
    for (int i = 0; i < 64; ++i)
    {
        SliceStep one = engine::sliceStep(g, i % 16, 16, 4);
        one.from += i / 16 * 16;
        CHECK(engine::sliceStep(g, i, 64, 4) == one);
    }
}

void rowsAddUp()
{
    // A roll on the last beat repeats what SHUFFLE plays there, beat 2
    const auto both = from({{2, 2, 0, 0}, 0}, 16, 4);
    CHECK((both == std::vector<int>{0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 4, 4, 4, 4}));
    // The last beat backward is its slices from the last to the first
    const auto back = from({{0, 0, 2, 0}, 0}, 16, 4);
    CHECK((back == std::vector<int>{0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 15, 14, 13, 12}));
    // The last two of four slices backward: the roll on the last one is now on the third
    const Groove rolled{{0, 2, 2, 0}, 0};
    CHECK(engine::sliceStep(rolled, 2, 4, 1) == (SliceStep{3, 4, false, true, true}));
    CHECK(engine::sliceStep(rolled, 3, 4, 1) == (SliceStep{2, 1, false, true, false}));
}

// Each click changes one more slice of each bar and leaves the others, whatever is on
void disturbGoesASliceAtATime()
{
    for (int rows = 1; rows < 16; ++rows)
        for (std::uint8_t pick = 1; pick <= engine::kGroovePicks; ++pick)
            for (const int slices : {4, 8, 16, 32})
                for (int d = 0; d < engine::kDisturbMax; ++d)
                {
                    Groove g;
                    for (std::size_t r = 0; r < g.pick.size(); ++r)
                        g.pick[r] = (rows >> r & 1) != 0 ? pick : std::uint8_t{0};
                    g.disturb = static_cast<std::uint8_t>(d);
                    Groove next = g;
                    ++next.disturb;
                    int n = 0;
                    for (int i = 0; i < slices; ++i)
                        n += engine::sliceStep(g, i, slices, 4) != engine::sliceStep(next, i, slices, 4) ? 1 : 0;
                    CHECK(n == (d < std::min(slices, 16) - 1 ? std::max(slices / 16, 1) : 0));
                    CHECK(engine::sliceStep(next, 0, slices, 4) == SliceStep{0});
                }
    CHECK(engine::sliceStep({{}, 15}, 15, 16, 4) == SliceStep{15}); // nothing on, nothing to disturb
}

// The patterns and the rules as released: a saved take must sound the same with every later version. Never change the
// number.
void savedGroovesHold()
{
    std::uint32_t sum = 0;
    for (int disturb = 0; disturb <= engine::kDisturbMax; disturb += 5)
        for (int row = 0; row <= engine::kGrooveRows; ++row) // each on its own, then all of them
            for (std::uint8_t pick = 1; pick <= engine::kGroovePicks; ++pick)
                for (const int perBeat : {1, 2, 4})
                    for (int i = 0; i < 31; ++i)
                    {
                        Groove g = row < engine::kGrooveRows ? engine::toggled({}, row, pick)
                                                             : Groove{{pick, pick, pick, pick}, 0};
                        g.disturb = static_cast<std::uint8_t>(disturb);
                        const SliceStep s = engine::sliceStep(g, i, 31, perBeat);
                        sum = sum * 31 + static_cast<std::uint32_t>(s.from * 64 + s.parts * 4 + (s.silent ? 2 : 0) +
                                                                    (s.back ? 1 : 0));
                    }
    CHECK(sum == 0xb971ceadu);
}

// Another one is a row away, never more than two rows on, and among the first picks of a row when asked for those
void variedStaysClose()
{
    for (const int picks : {engine::kGroovePicks, 2})
    {
        engine::Groove g;
        for (std::uint32_t roll = 0; roll < 5000; ++roll)
        {
            const auto to = engine::varied(g, roll * 2654435761u >> 7, picks);
            int on = 0, changed = 0;
            for (std::size_t i = 0; i < to.pick.size(); ++i)
            {
                CHECK(to.pick[i] <= picks);
                on += to.pick[i] != 0 ? 1 : 0;
                changed += to.pick[i] != g.pick[i] && to.pick[i] != 0 ? 1 : 0;
            }
            CHECK(on >= 1 && on <= 2 && changed == 1);
            g = to;
        }
    }
    // From a wild one of the player's, a gentle one of the same row is a change too
    for (std::uint32_t roll = 0; roll < 16; ++roll)
        CHECK(engine::varied(engine::Groove{{4, 4, 4, 4}}, roll, 2) != (engine::Groove{{4, 4, 4, 4}}));
}
} // namespace

int main()
{
    variedStaysClose();
    rowsAreRadios();
    tablesReadWell();
    everyPickChangesSomething();
    picksOfABarDiffer();
    stepsStayInTheTake();
    everyBarIsTheSame();
    rowsAddUp();
    disturbGoesASliceAtATime();
    savedGroovesHold();
    std::printf(failures == 0 ? "groove: ok\n" : "groove: %d failed\n", failures);
    return failures == 0 ? 0 : 1;
}
