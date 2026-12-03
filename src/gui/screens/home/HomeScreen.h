// The home screen: "rephrase" and its version, and LINE IN's last 4 seconds as a waveform with its meter beside it,
// which shows audio arrives. Black, white text, thin lines and square corners, colour only for the version and for
// levels near clipping.
#pragma once

#include "gui/core/Widget.h"
#include "gui/render/DrawList.h"
#include "gui/screens/home/HomeView.h"

namespace gui::home
{
class HomeScreen
{
public:
    void build(DrawList& dl, const HomeView& view, const UiContext& ctx) const;
};
} // namespace gui::home
