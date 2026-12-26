// Regroove: a take's slices rearranged into variations of it. Four rows, SHUFFLE, STUTTER, REVERSE and MUTE, each off
// or on one of four patterns, from subtle to wild, and any of them together. The patterns are written by hand for a
// bar, so a pad always plays the same one. DISTURB moves away from them, one more slice of each bar a step. What a
// slice plays comes from the picks and DISTURB alone. A saved session holds only those: changing the patterns or the
// rules here changes the takes already saved (tests/groove_test.cpp holds them). Plain code for the audio thread, no
// allocation.
#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <iterator>

namespace engine
{
enum class GrooveRow : std::uint8_t
{
    Shuffle, // slices play in the place of others
    Stutter, // slices repeat, whole or their start
    Reverse, // slices play backward
    Mute,    // slices drop out
};
inline constexpr int kGrooveRows = 4;
inline constexpr int kGroovePicks = 4;

// What VARY can be, in bars. Turned on, it starts at kVaryFirst.
inline constexpr int kVaryBars[] = {0, 8, 16, 32};
inline constexpr int kVaryFirst = 16;
inline constexpr bool isVary(int bars) noexcept
{
    return std::find(std::begin(kVaryBars), std::end(kVaryBars), bars) != std::end(kVaryBars);
}

// DISTURB changes every slice of a bar but its first at its most, with 16 of them
inline constexpr int kDisturbMax = 15;

struct Groove
{
    std::array<std::uint8_t, kGrooveRows> pick{}; // 0 off, 1 to kGroovePicks
    std::uint8_t disturb = 0;                     // slices of each bar that leave the patterns, 0 to kDisturbMax
    std::uint8_t varyBars = 0; // VARY: it moves to a variation of itself and back every so many bars. 0: never
    bool operator==(const Groove&) const = default;

    bool on() const noexcept
    {
        return std::any_of(pick.begin(), pick.end(), [](std::uint8_t p) { return p != 0; });
    }
};

// A pad of a row pressed: its pick, or none when it was the one on
inline Groove toggled(Groove g, int row, int pick) noexcept
{
    auto& p = g.pick[static_cast<std::size_t>(row)];
    p = static_cast<std::uint8_t>(p == pick ? 0 : pick);
    return g;
}

// What plays in a slice's place
struct SliceStep
{
    int from = 0;  // the slice whose audio plays
    int parts = 1; // its start this many times, each as long as the slice's share
    bool silent = false;
    bool back = false;
    bool roll = false; // STUTTER changed it, for the screen
    bool operator==(const SliceStep&) const = default;
};

namespace groove
{
inline constexpr int kSizes = 5, kMaxSize = 16; // 1, 2, 4, 8 and 16 slices

// A pattern has a character for each slice. `order` is the slice that plays there, in hexadecimal. `how` is how many
// times STUTTER plays its start, what MUTE drops (-) and what REVERSE plays backward (<), whose order turns with it so
// neighbours sound as one.
struct Pattern
{
    const char* order;
    const char* how;
};
inline constexpr const char* kStraight = "0123456789abcdef";
inline constexpr const char* kWhole = "................";

// The first slice of a pattern stays, so a groove keeps its one. A round of a single slice has the first table.
inline constexpr Pattern kPatterns[kSizes][kGrooveRows][kGroovePicks] = {
    {
        {{"0", "."}, {"0", "."}, {"0", "."}, {"0", "."}},
        {{"0", "2"}, {"0", "4"}, {"0", "4"}, {"0", "8"}},
        {{"0", "<"}, {"0", "<"}, {"0", "<"}, {"0", "<"}},
        {{"0", "."}, {"0", "."}, {"0", "."}, {"0", "."}},
    },
    {
        {{"00", ".."}, {"00", ".."}, {"00", ".."}, {"00", ".."}},
        {{"01", "12"}, {"01", "14"}, {"00", "12"}, {"00", "14"}},
        {{"01", ".<"}, {"01", ".<"}, {"01", ".<"}, {"01", ".<"}},
        {{"01", ".-"}, {"01", ".-"}, {"01", ".-"}, {"01", ".-"}},
    },
    {
        {{"0321", "...."}, {"0121", "...."}, {"0132", "...."}, {"0312", "...."}},
        {{"0123", "1112"}, {"0123", "1114"}, {"0122", "1124"}, {"0022", "1224"}},
        {{"0123", "...<"}, {"0132", "..<<"}, {"0123", ".<.<"}, {"0321", ".<<<"}},
        {{"0123", "...-"}, {"0123", "..--"}, {"0123", ".-.-"}, {"0123", ".---"}},
    },
    {
        {{"01274563", "........"}, {"01234523", "........"}, {"01237654", "........"}, {"03617425", "........"}},
        {{"01234567", "11111112"}, {"01234566", "11111122"}, {"01234444", "11111124"}, {"00224466", "12121244"}},
        {{"01234567", ".......<"}, {"01234576", "......<<"}, {"01234567", ".<.<.<.<"}, {"01237654", "....<<<<"}},
        {{"01234567", ".......-"}, {"01234567", "......--"}, {"01234567", "..-.-.-."}, {"01234567", ".--.--.-"}},
    },
    {
        {{"012345e789abcd6f", kWhole},              // the offbeats of beats 2 and 4 trade places
         {"0123456789ab4567", kWhole},              // beat 4 plays beat 2
         {"01234567efcdab89", kWhole},              // the second half turned around
         {"0167cd23ef8945ab", kWhole}},             // the whole bar reordered
        {{"0123456789abcdee", "1111111111111122"},  // a roll on the last half beat
         {"0123456789abcccc", "1111111111111111"},  // on the last beat
         {"0123456789898888", "1111111111111122"},  // one that speeds up over two beats
         {"0022446688aaccee", "1212121212124444"}}, // all through the bar
        {{"0123456789abcdfe", "..............<<"},  // the last half beat backward
         {"0123456789abfedc", "............<<<<"},  // the last beat
         {"0132457689bacdfe", "..<<..<<..<<..<<"},  // every offbeat
         {"01234567fedcba98", "........<<<<<<<<"}}, // the second half
        {{kStraight, "..............--"},           // the last half beat drops out
         {kStraight, "............----"},           // beat 4
         {kStraight, ".-..--..--..--.."},           // all but the offbeats
         {kStraight, ".--.--.---.--.--"}},          // a few hits left
    },
};
// The order DISTURB reaches a pattern's slices in: the ones between the beats first, late in the bar, the beats last
inline constexpr const char* kDisturbed[kSizes] = {"", "1", "312", "7351624", "f7b3d591e6a2c48"};

constexpr int digit(char c) noexcept
{
    return c >= 'a' ? c - 'a' + 10 : c - '0';
}

// The pattern a slice of a round is in: a bar's, or a shorter one where less is left of the round
struct Place
{
    int first = 0; // the pattern's first slice, in the round
    int size = 1;
    int table = 0; // its patterns in kPatterns
    bool plain = false;
};
inline Place placeOf(int slice, int slices, int perBeat) noexcept
{
    const int bar = std::clamp(4 * perBeat, 1, kMaxSize);
    Place p{slice / bar * bar, 1, 0, false};
    for (int left = std::min(bar, slices - p.first);;)
    {
        for (p.size = 1, p.table = 0; p.size * 2 <= left; ++p.table)
            p.size *= 2;
        if (slice < p.first + p.size)
            break;
        p.first += p.size;
        left -= p.size;
    }
    p.plain = p.size == 1 && slices > 1; // one left over
    return p;
}

// DISTURB's step `n`: another change to a slice, of a row that is on, each in turn. One that dropped out comes back.
inline void disturb(SliceStep& s, GrooveRow row, int size, int perBeat) noexcept
{
    if (s.silent)
    {
        s.silent = false;
        return;
    }
    switch (row)
    {
    case GrooveRow::Shuffle: // the same place of another beat
        s.from = (s.from + (size > perBeat ? perBeat : 1)) % size;
        break;
    case GrooveRow::Stutter:
        s.parts = s.parts > 1 ? 1 : 2;
        s.roll = true;
        break;
    case GrooveRow::Mute:
        s.silent = true;
        break;
    case GrooveRow::Reverse:
        s.back = ! s.back;
        break;
    }
}
} // namespace groove

// What the slice `slice` of a round of `slices` plays, `perBeat` of them in a beat
inline SliceStep sliceStep(const Groove& g, int slice, int slices, int perBeat) noexcept
{
    SliceStep s{slice};
    const groove::Place place = groove::placeOf(slice, slices, perBeat);
    if (! g.on() || place.plain)
        return s;
    const int at = slice - place.first;
    const auto pattern = [&](GrooveRow row) -> const groove::Pattern*
    {
        const int r = static_cast<int>(row), pick = g.pick[static_cast<std::size_t>(r)];
        return pick >= 1 && pick <= kGroovePicks ? &groove::kPatterns[place.table][r][pick - 1] : nullptr;
    };
    // Each row takes what the one before it plays there: a roll repeats a shuffled slice
    s.from = at;
    if (const auto* p = pattern(GrooveRow::Reverse))
    {
        s.from = groove::digit(p->order[s.from]);
        s.back = p->how[at] == '<';
    }
    if (const auto* p = pattern(GrooveRow::Stutter))
    {
        const int held = groove::digit(p->order[s.from]);
        s.parts = groove::digit(p->how[s.from]); // a roll turned around goes where its slice goes
        s.roll = held != s.from || s.parts > 1;
        s.from = held;
    }
    if (const auto* p = pattern(GrooveRow::Shuffle))
        s.from = groove::digit(p->order[s.from]);
    if (const auto* p = pattern(GrooveRow::Mute))
        s.silent = p->how[at] == '-';

    std::array<GrooveRow, kGrooveRows> on{};
    int rows = 0;
    for (int r = 0; r < kGrooveRows; ++r)
        if (g.pick[static_cast<std::size_t>(r)] != 0)
            on[static_cast<std::size_t>(rows++)] = static_cast<GrooveRow>(r);
    const char* order = groove::kDisturbed[place.table];
    for (int i = 0; i < std::min<int>(g.disturb, place.size - 1); ++i)
        if (groove::digit(order[i]) == at)
            groove::disturb(s, on[static_cast<std::size_t>(i % rows)], place.size, std::max(perBeat, 1));
    s.from += place.first;
    s.roll = s.roll && (s.from != slice || s.parts > 1); // the same as it was: nothing to show
    return s;
}

// Another groove one row away from `g`, so it stays the same loop. `roll` is any number, and picks which, among the
// `picks` gentlest of its row. At most two rows are on, so it never falls apart.
inline Groove varied(Groove g, std::uint32_t roll, int picks = kGroovePicks) noexcept
{
    using R = GrooveRow;
    // Order and rolls change a loop the most and hurt it the least. Two in a row are never the same
    constexpr std::array<R, 8> kRows{R::Shuffle, R::Stutter, R::Shuffle, R::Mute,
                                     R::Stutter, R::Shuffle, R::Reverse, R::Stutter};
    const auto row = static_cast<std::size_t>(kRows[roll % kRows.size()]);
    const int was = g.pick[row];
    const bool among = was != 0 && was <= picks; // the one it has is no variation
    int pick = 1 + static_cast<int>(roll / kRows.size() % static_cast<std::uint32_t>(among ? picks - 1 : picks));
    if (among && pick >= was)
        ++pick;
    g.pick[row] = static_cast<std::uint8_t>(pick);
    int on = 0;
    for (std::size_t i = 0; i < g.pick.size(); ++i) // this one and one more
        if (i != row && g.pick[i] != 0 && ++on > 1)
            g.pick[i] = 0;
    return g;
}

// What VARY makes of a take's groove over the bars: the groove itself, a gentle variation, itself again, another one.
// Counted from its launch or from the last change of the groove. `seed` is the take's own, so two takes differ.
class GrooveTurns
{
public:
    const Groove& now() const noexcept { return now_; }
    // The player changed the groove: counted again from here
    void restart(const Groove& own) noexcept
    {
        now_ = own;
        bars_ = 0;
    }
    // From the take's top, its clock at 0 again
    void launch(const Groove& own) noexcept
    {
        restart(own);
        bar_ = 0;
    }
    // The take is `at` bars into its clock. Only a bar it goes into counts: a clock set back a little does not count
    // the same one twice.
    void follow(const Groove& own, std::int64_t at, std::uint32_t seed) noexcept
    {
        const bool next = at == bar_ + 1;
        if (next || at > bar_ || at < bar_ - 1)
            bar_ = at;
        if (! next || own.varyBars == 0 || ++bars_ % own.varyBars != 0)
            return;
        const std::uint32_t turn = bars_ / own.varyBars;
        now_ = own;
        if (turn % 2 == 0)
            return;
        const std::uint32_t n = seed + turn / 2;
        now_ = varied(own, n % 8 + (n + n / 8) % 2 * 8, kGentlePicks);
        if (! own.on())
            now_.disturb = 0; // not heard in the groove itself
    }

private:
    static constexpr int kGentlePicks = 2;
    Groove now_{};
    std::uint32_t bars_ = 0;
    std::int64_t bar_ = 0;
};
} // namespace engine
