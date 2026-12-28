// TRACK: the pads pick the selected take and launch nothing. A tap of its key leaves it on, or off. Held, the key turns
// it over for as long as it is down. A page can ask for it on or off: its own pads or knobs need it so, and what was
// there before comes back when the page is left.
//
// Plain code for the UI thread, tested on the host (tests/track_mode_test.cpp).
#pragma once

#include <optional>

namespace app
{
class TrackMode
{
public:
    static constexpr double kHoldMs = 300; // a press this long ends with the key

    bool on() const noexcept { return on_; }

    void press(double nowMs) noexcept
    {
        on_ = ! on_;
        downMs_ = nowMs;
        used_ = false;
    }
    void release(double nowMs) noexcept
    {
        if (downMs_ && (used_ || nowMs - *downMs_ >= kHoldMs))
            on_ = ! on_;
        downMs_.reset();
    }
    // A pad pressed: with the key down, it was held for that pad
    void pad() noexcept { used_ = true; }

    // The page shown now, and whether it asks for the mode on or off, or for nothing
    void page(std::optional<bool> wish) noexcept
    {
        if (wish)
        {
            if (! before_)
                before_ = settled();
            on_ = *wish;
        }
        else if (before_)
        {
            on_ = *before_;
            before_.reset();
        }
        else
            return;
        downMs_.reset();
    }
    void off() noexcept { *this = {}; }
    // The key's release was lost
    void letGo() noexcept
    {
        on_ = settled();
        downMs_.reset();
    }

private:
    bool settled() const noexcept { return downMs_ ? ! on_ : on_; } // without the key

    bool on_ = false, used_ = false;
    std::optional<double> downMs_;
    std::optional<bool> before_; // under a page that asked
};
} // namespace app
