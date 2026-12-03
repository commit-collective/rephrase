// The home screen: "rephrase" and its version, the players on Pro DJ Link and the one it follows, the knobs' take
// settings, LINE IN's last 2.5 seconds as a waveform with its meter beside it, and the takes as the pads lie. Black,
// white text, thin lines and square corners. Colour only where it means something: the version, the followed
// player's frame, on air, master, sync, a take in the headphones, a take off the deck's tempo and levels near
// clipping. Red is for errors and clipping only.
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
