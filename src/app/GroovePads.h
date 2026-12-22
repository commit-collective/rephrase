// The pads on the SLICE page: the variations of the selected take's groove, four rows of four. A tap turns one on, in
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
        auto& h = held_[static_cast<std::size_t>(row)];
        // A second pad of the row while one is held: what was on before the first is still what comes back
        const bool again = h.pad >= 0 && h.take == take;
        h = {pad, take, nowMs, again ? h.before : now.pick[static_cast<std::size_t>(row)]};
        return engine::toggled(now, row, groovePick(pad));
    }

    // The take whose row goes back as a fill ends. None after a tap, or for a pad another of its row took over from.
    std::optional<Take> release(int pad, double nowMs) noexcept
    {
        auto& h = held_[static_cast<std::size_t>(grooveRow(pad))];
        if (h.pad != pad)
            return {};
        h.pad = -1;
        return nowMs - h.sinceMs >= kFillMs ? std::optional(h.take) : std::nullopt;
    }
    engine::Groove back(int pad, engine::Groove now) const noexcept
    {
        const auto row = static_cast<std::size_t>(grooveRow(pad));
        now.pick[row] = held_[row].before;
        return now;
    }

    bool held() const noexcept
    {
        for (const auto& h : held_)
            if (h.pad >= 0)
                return true;
        return false;
    }
    void cancel() noexcept { held_ = {}; } // what is on stays

private:
    struct Held
    {
        int pad = -1;
        Take take;
        double sinceMs = 0;
        std::uint8_t before = 0;
    };
    std::array<Held, engine::kGrooveRows> held_{};
};
} // namespace app
