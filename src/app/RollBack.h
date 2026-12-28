// The way back from MODE's rolls: what was there before the first of them. Something changed by hand since is a new
// start, so going back never undoes it. Plain code, tested on the host (tests/home_commands_test.cpp).
#pragma once

#include <optional>

namespace app
{
template <class T> class RollBack
{
public:
    void rolled(const T& was, const T& now)
    {
        if (! now_ || ! (*now_ == was))
            from_ = was;
        now_ = now;
    }
    // What to go back to from `now`, once. None when `now` is not what the last roll gave.
    std::optional<T> back(const T& now)
    {
        if (! now_ || ! (*now_ == now))
            return {};
        now_.reset();
        return from_;
    }

private:
    T from_{};
    std::optional<T> now_;
};
} // namespace app
