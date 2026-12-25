// The pads on HOT SLICE: the variations of the selected take's groove, four rows of four. A tap turns one on, in
// the place of the other in its row, or off again. One held is a fill: let go, its row is back to what it was.
// Plain code, tested on the host (tests/groove_pads_test.cpp).
#pragma once

#include "engine/Groove.h"

#include <array>
#include <cstdint>
#include <optional>

namespace app
{
inline constexpr double kFillMs = 300; // held longer, a pad is a fill

// The row and the pick of a pad, 0 to 15 from the bottom left. SHUFFLE is the panel's top row, as on the screen.
inline constexpr int grooveRow(int pad) noexcept
{
    return engine::kGrooveRows - 1 - pad / engine::kGroovePicks;
}
inline constexpr int groovePick(int pad) noexcept
{
    return pad % engine::kGroovePicks + 1;
}

class GroovePads
{
public:
    // The take a pad was pressed on
    struct Take
    {
        int slot = -1;
        std::uint32_t id = 0;
        bool operator==(const Take&) const = default;
    };

    engine::Groove press(int pad, const Take& take, double nowMs, const engine::Groove& now) noexcept
    {
        const int row = grooveRow(pad);
        std::uint8_t before = now.pick[static_cast<std::size_t>(row)];
        // A second pad of the row while one is held: what was on before the first is still what comes back
        for (int i = 0; i < kPads; ++i)
            if (auto& h = held_[static_cast<std::size_t>(i)]; h.down && grooveRow(i) == row && h.take == take)
            {
                before = h.before;
                h.down = false;
            }
        held_[static_cast<std::size_t>(pad)] = {true, take, nowMs, before};
        return engine::toggled(now, row, groovePick(pad));
    }

    // The take whose row goes back as a fill ends. None after a tap, or for a pad another of its row took over from.
    std::optional<Take> release(int pad, double nowMs) noexcept
    {
        auto& h = held_[static_cast<std::size_t>(pad)];
        if (! h.down)
            return {};
        h.down = false;
        return nowMs - h.sinceMs >= kFillMs ? std::optional(h.take) : std::nullopt;
    }
    engine::Groove back(int pad, engine::Groove now) const noexcept
    {
        now.pick[static_cast<std::size_t>(grooveRow(pad))] = held_[static_cast<std::size_t>(pad)].before;
        return now;
    }

    bool held() const noexcept
    {
        for (const auto& h : held_)
            if (h.down)
                return true;
        return false;
    }
    void cancel() noexcept { held_ = {}; } // what is on stays

    static constexpr int kPads = engine::kGrooveRows * engine::kGroovePicks;

private:
    struct Held // a pad's own, so fills on two takes end each on its own
    {
        bool down = false;
        Take take;
        double sinceMs = 0;
        std::uint8_t before = 0;
    };
    std::array<Held, kPads> held_{};
};
} // namespace app
