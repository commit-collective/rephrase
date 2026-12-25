// The short reason a pad shows for a while when a take cannot be made, from the engine's event (engine/Takes.h).
// Plain code, tested on the host (tests/modes_test.cpp).
#pragma once

#include "engine/Takes.h"

#include <string_view>

namespace app
{
inline constexpr double kNoticeMs = 2000; // how long a pad shows it

// The reason, or empty when the event is not a refusal.
inline std::string_view takeNotice(const engine::TakeEvent& e) noexcept
{
    using K = engine::TakeEvent::Kind;
    if (e.kind == K::Lost)
        return "LOST";
    if (e.kind != K::Refused)
        return {};
    switch (static_cast<int>(e.value))
    {
    case 0:
        return "NO BEATS"; // the input deck gives none: stopped, or not on the link
    case 1:
        return "TOO SHORT"; // not that much of its audio is held yet
    case 2:
        return "TOO SOON"; // the deck has not played that long since it started
    case engine::kRefusedOnMain:
        return "ON MAIN"; // the pad was to give way, and it is on its way to MAIN
    default:
        return "REFUSED";
    }
}
} // namespace app
