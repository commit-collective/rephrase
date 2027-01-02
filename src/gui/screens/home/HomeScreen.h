// The home screen: "Rephrase" and its version, the players on Pro DJ Link and the one it follows, the knobs' take
// settings, LINE IN's last 2.5 seconds as a waveform with its meter beside it, and the takes as the pads lie. Black,
// white text, thin lines and square corners. Colour only where it means something: the version, the followed
// player's frame, on air, master, sync, CUE, a take off the deck's tempo and levels near
// clipping. Red is for errors and clipping only.
#pragma once

#include "gui/core/Widget.h"
#include "gui/render/DrawList.h"
#include "gui/screens/home/HomeView.h"

#include <span>
#include <string>
#include <string_view>

namespace gui::home
{
// The title row of a page that is drawn over the home screen
struct PageTitle
{
    std::string_view title;
    std::string status;                     // what is going on, before the last note
    std::string rest;                       // when there is neither
    float right = 0;                        // where the row ends
    std::span<const std::string> path = {}; // beside the title, which place of the page this is
};
// What such a page has round its content: the header, the title row and the knobs' strip
void pageAround(DrawList& dl, const HomeView& view, const PageTitle& title, const UiContext& ctx);

class HomeScreen
{
public:
    void build(DrawList& dl, const HomeView& view, const UiContext& ctx) const;
};
} // namespace gui::home
