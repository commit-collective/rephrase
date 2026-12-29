// The browse knob on the home screen: a cursor over the deck tiles, 1 to 4, then the pads with a take, down the screen:
// the top row first, 13 to 16, and the bottom one, 1 to 4, last. A turn moves it, a press acts on what it is on, and it
// hides after kBrowseIdleMs without a turn. SHIFT and a turn zooms the timeline. Plain code, tested on the host
// (tests/modes_test.cpp).
#pragma once

#include <algorithm>
#include <array>
#include <cstdint>

namespace app
{
inline constexpr double kBrowseIdleMs = 5000;

struct BrowseItem
{
    enum class Kind : std::uint8_t
    {
        None,
        Deck, // index: the player, 1 to 4
        Take, // index: the pad, 0 to 15
    };
    Kind kind = Kind::None;
    int index = 0;
    bool operator==(const BrowseItem&) const = default;
};

// What a press does: the deck becomes the input, or the take is selected for the knobs. -1 for nothing.
struct BrowseAction
{
    int input = -1;
    int select = -1;
};
inline BrowseAction browseAction(const BrowseItem& item) noexcept
{
    BrowseAction a;
    if (item.kind == BrowseItem::Kind::Deck)
        a.input = item.index;
    else if (item.kind == BrowseItem::Kind::Take)
        a.select = item.index;
    return a;
}

class BrowseCursor
{
public:
    using Takes = std::array<bool, 16>; // the pads with a take

    // A turn. The first one after the cursor hid shows it where it was, on deck 1 the very first time.
    void turn(int steps, const Takes& takes, double nowMs) noexcept
    {
        std::array<BrowseItem, 20> items{};
        const int count = list(takes, items);
        int at = place(items, count);
        if (shown(nowMs))
            at = std::clamp(at + steps, 0, count - 1);
        item_ = items[static_cast<std::size_t>(at)];
        lastMs_ = nowMs;
    }
    // Shown again, as a press does, without moving.
    void wake(const Takes& takes, double nowMs) noexcept { turn(0, takes, nowMs); }
    bool shown(double nowMs) const noexcept
    {
        return item_.kind != BrowseItem::Kind::None && nowMs - lastMs_ < kBrowseIdleMs;
    }
    BrowseItem item() const noexcept { return item_; }

private:
    // The pad at a place down the screen, and the place of a pad: the rows swap ends either way
    static constexpr int down(int i) noexcept { return 4 * (3 - i / 4) + i % 4; }
    static int list(const Takes& takes, std::array<BrowseItem, 20>& out) noexcept
    {
        int n = 0;
        for (int d = 1; d <= 4; ++d)
            out[static_cast<std::size_t>(n++)] = {BrowseItem::Kind::Deck, d};
        for (int i = 0; i < 16; ++i)
            if (takes[static_cast<std::size_t>(down(i))])
                out[static_cast<std::size_t>(n++)] = {BrowseItem::Kind::Take, down(i)};
        return n;
    }
    // Where the cursor is in the list. A take gone since: the item after it, or the last.
    int place(const std::array<BrowseItem, 20>& items, int count) const noexcept
    {
        if (item_.kind == BrowseItem::Kind::None)
            return 0;
        const auto order = [](const BrowseItem& b)
        { return b.kind == BrowseItem::Kind::Deck ? b.index - 1 : 4 + down(b.index); };
        for (int i = 0; i < count; ++i)
            if (order(items[static_cast<std::size_t>(i)]) >= order(item_))
                return i;
        return count - 1;
    }

    BrowseItem item_;
    double lastMs_ = -1e12;
};

// SHIFT and the browse knob: the timeline's span, the settings' bars times 2 to the zoom, kept to 1 to 16 bars
inline constexpr int kZoomMin = -2, kZoomMax = 2;
inline int zoomedBars(int bars, int zoom) noexcept
{
    zoom = std::clamp(zoom, kZoomMin, kZoomMax);
    return std::clamp(zoom >= 0 ? bars << zoom : bars >> -zoom, 1, 16);
}
} // namespace app
