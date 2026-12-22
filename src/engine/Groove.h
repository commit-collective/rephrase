// Regroove: a take's slices rearranged into variations of it. Four rows, SHUFFLE, STUTTER, SPACE and REVERSE, each off
// or on one of four picks, from subtle to wild, and any of them together. A row's version is which of its many
// variations plays: EVOLVE asks for the next ones.
// What a slice plays comes from the picks and the versions alone, so a groove always sounds the same. A saved session
// holds only those: changing the rules here changes the takes already saved (tests/groove_test.cpp holds them).
// Plain code for the audio thread, no allocation.
#pragma once

#include <algorithm>
#include <array>
#include <cstdint>

namespace engine
{
enum class GrooveRow : std::uint8_t
{
    Shuffle, // slices play in the place of others
    Stutter, // slices repeat their start
    Space,   // slices drop out
    Reverse, // slices play backward
};
inline constexpr int kGrooveRows = 4;
inline constexpr int kGroovePicks = 4;

struct Groove
{
    std::array<std::uint8_t, kGrooveRows> pick{};     // 0 off, 1 to kGroovePicks
    std::array<std::uint16_t, kGrooveRows> version{}; // which variation of each row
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
// EVOLVE: another version of each row that is on, `steps` on from its own or back. The others stay as they are.
inline constexpr int kGrooveVersions = 1000;
inline Groove evolved(Groove g, int steps = 1) noexcept
{
    for (std::size_t r = 0; r < g.pick.size(); ++r)
        if (g.pick[r] != 0)
            g.version[r] = static_cast<std::uint16_t>(std::clamp(g.version[r] + steps, 0, kGrooveVersions - 1));
    return g;
}
// The version shown: the furthest of the rows that are on
inline int versionOf(const Groove& g) noexcept
{
    int v = 0;
    for (std::size_t r = 0; r < g.pick.size(); ++r)
        if (g.pick[r] != 0)
            v = std::max<int>(v, g.version[r]);
    return v;
}

// What plays in a slice's place
struct SliceStep
{
    int from = 0;  // the slice whose audio plays
    int parts = 1; // its start this many times, each as long as the slice's share
    bool silent = false;
    bool back = false;
    bool operator==(const SliceStep&) const = default;
};

namespace groove
{
// A row chooses its slices among every kBlock of them, so its changes spread over the take, and a slice's start costs
// the audio thread the same in a long one.
inline constexpr int kBlock = 16;
// Of a row's pick: how many slices of a block it changes
inline constexpr int kShare[kGrooveRows][kGroovePicks] = {
    {3, 6, 9, 14}, // Shuffle
    {2, 4, 6, 10}, // Stutter
    {2, 4, 6, 9},  // Space
    {2, 4, 7, 12}, // Reverse
};
inline std::uint32_t mix(std::uint32_t x) noexcept // Murmur3's finalizer: close numbers come out far apart
{
    x ^= x >> 16;
    x *= 0x85ebca6bu;
    x ^= x >> 13;
    x *= 0xc2b2ae35u;
    return x ^ (x >> 16);
}
inline std::uint32_t draw(const Groove& g, int row, int slice, std::uint32_t what) noexcept
{
    const auto r = static_cast<std::size_t>(row);
    const std::uint32_t key = (static_cast<std::uint32_t>(row) << 24) ^
                              (static_cast<std::uint32_t>(g.version[r]) << 4) ^
                              (static_cast<std::uint32_t>(g.pick[r]) << 20) ^ (what << 28);
    return mix(mix(key + 0x9e3779b9u) + static_cast<std::uint32_t>(slice));
}
// The block of slices around one, as a row sees it: it changes the ones with the lowest draws, and at least one in the
// round (two for SHUFFLE, which swaps them). The round's first slice stays, so a groove keeps its one, unless it is
// alone.
class Block
{
public:
    Block(const Groove& g, GrooveRow which, int slice, int slices) noexcept
        : from_(slice / kBlock * kBlock), size_(std::min(kBlock, slices - from_)), alone_(slices <= 1)
    {
        const int row = static_cast<int>(which), pick = g.pick[static_cast<std::size_t>(row)];
        if (pick < 1 || pick > kGroovePicks)
            return;
        const int share = (size_ * kShare[row][pick - 1] + kBlock / 2) / kBlock;
        const int least = which == GrooveRow::Shuffle ? 2 : 1;
        count_ = from_ == 0 ? std::max(share, least) : share;
        if (alone_)
            count_ = which == GrooveRow::Stutter || which == GrooveRow::Reverse ? 1 : 0;
        for (int i = 0; i < size_; ++i)
            draws_[static_cast<std::size_t>(i)] = draw(g, row, from_ + i, 0);
    }
    bool changes(int slice) const noexcept
    {
        if (count_ == 0 || (slice == 0 && ! alone_))
            return false;
        int before = 0;
        for (int i = from_ == 0 ? 1 : 0; i < size_; ++i)
            before += lower(from_ + i, slice) ? 1 : 0;
        return before < count_;
    }
    // For a changed slice, the changed one it plays: the next in the order of the draws, and the first for the last, so
    // they trade places and none is lost. Only those `each` apart, or -1 when there is no other.
    int swapped(int slice, int each) const noexcept
    {
        int next = -1, first = -1;
        for (int i = from_ + (slice - from_) % each; i < from_ + size_; i += each)
        {
            if (i == slice || ! changes(i))
                continue;
            if (lower(slice, i) && (next < 0 || lower(i, next)))
                next = i;
            if (first < 0 || lower(i, first))
                first = i;
        }
        return next >= 0 ? next : first;
    }

private:
    std::uint32_t at(int slice) const noexcept { return draws_[static_cast<std::size_t>(slice - from_)]; }
    bool lower(int a, int b) const noexcept { return at(a) < at(b) || (at(a) == at(b) && a < b); }

    int from_, size_;
    bool alone_;
    int count_ = 0; // how many it changes
    std::array<std::uint32_t, kBlock> draws_{};
};
inline bool changes(const Groove& g, GrooveRow which, int slice, int slices) noexcept
{
    return g.pick[static_cast<std::size_t>(which)] != 0 && Block(g, which, slice, slices).changes(slice);
}
} // namespace groove

// What the slice `slice` of a round of `slices` plays, `perBeat` of them in a beat. The gentler half of SHUFFLE takes
// from the same place in another beat, so a kick stays a kick.
inline SliceStep sliceStep(const Groove& g, int slice, int slices, int perBeat) noexcept
{
    SliceStep s{slice};
    if (const groove::Block block(g, GrooveRow::Shuffle, slice, slices); block.changes(slice))
    {
        const std::uint32_t d = groove::draw(g, static_cast<int>(GrooveRow::Shuffle), slice, 1);
        const int each = std::max(perBeat, 1), place = slice % each;
        const int alike = (slices - place + each - 1) / each; // the slices at that place of a beat
        const bool gentle = g.pick[static_cast<std::size_t>(GrooveRow::Shuffle)] <= 2 && alike > 1;
        if (const int other = block.swapped(slice, gentle ? each : 1); other >= 0)
            s.from = other;
        else if (gentle) // alone at its place: a copy from another beat
            s.from =
                (slice / each + 1 + static_cast<int>(d % static_cast<std::uint32_t>(alike - 1))) % alike * each + place;
        else
            s.from = (slice + 1 + static_cast<int>(d % static_cast<std::uint32_t>(std::max(slices - 1, 1)))) % slices;
    }
    if (groove::changes(g, GrooveRow::Stutter, slice, slices))
    {
        // Halves, then quarters too, then eighths
        const int kinds = std::max(static_cast<int>(g.pick[static_cast<std::size_t>(GrooveRow::Stutter)]) - 1, 1);
        s.parts =
            2 << (groove::draw(g, static_cast<int>(GrooveRow::Stutter), slice, 1) % static_cast<std::uint32_t>(kinds));
    }
    s.silent = groove::changes(g, GrooveRow::Space, slice, slices);
    s.back = groove::changes(g, GrooveRow::Reverse, slice, slices);
    return s;
}
} // namespace engine
