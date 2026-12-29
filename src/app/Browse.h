// The browse knob on the home screen: it zooms view C's timeline. Plain code, tested on the host
// (tests/modes_test.cpp).
#pragma once

#include <algorithm>

namespace app
{
// The timeline's span, the settings' bars times 2 to the zoom, kept to 1 to 16 bars
inline constexpr int kZoomMin = -2, kZoomMax = 2;
inline int zoomedBars(int bars, int zoom) noexcept
{
    zoom = std::clamp(zoom, kZoomMin, kZoomMax);
    return std::clamp(zoom >= 0 ? bars << zoom : bars >> -zoom, 1, 16);
}
} // namespace app
