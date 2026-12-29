// What the views with a time axis share: the axis with now fixed on it, the bars, and the waveforms along it.
#pragma once

#include "gui/core/Widget.h"
#include "gui/render/DrawList.h"
#include "gui/screens/home/HomeLayout.h"
#include "gui/screens/home/HomeView.h"
#include "gui/screens/home/WaveDraw.h"
#include "gui/theme/Theme.h"

#include <array>
#include <cmath>
#include <cstdint>
#include <span>
#include <string_view>

namespace gui::home
{
// The time axis across a box: now fixed at the share of the span behind it, the beats evenly spaced. Now is `into` its
// pixel, so a place keeps to whole pixels and steps to the next one when the waveforms do.
struct Axis
{
    float nowX, perBeat, into;
    float at(float beats) const { return nowX + into + beats * perBeat; }
    float x(float beats) const { return std::floor(at(beats) + kSettled); }
    // Off the whole pixels, where many places are: those would flicker between two
    static constexpr float kSettled = 0.02f;
};

inline Axis axisOf(const TimelineView& t, const RectF& r, float into)
{
    const float span = t.backBeats + t.aheadBeats;
    return {std::round(r.x + r.w * t.backBeats / span), r.w / span, into};
}

// The bars and beats of a deck whose bar is at `phase` now, as Deckbench draws a deck's strip: every other bar a
// little lighter, the downbeats in red and the beats in a dimmer grey, all full height, the past dimmer. `bar` is the
// number of the bar now is in: a shade goes with its bar as it scrolls by. `scale` is one of the deck's beats in the
// master's: its bars at its own tempo.
void beatGrid(DrawList& dl, const ::gui::tokens::Palette& p, const TimelineView& t, const Axis& a, const RectF& r,
              float phase, std::int64_t barNow, float scale = 1);
// LINE IN or MAIN, up to now
void pastWave(DrawList& dl, const HomeView& view, const std::array<base::WaveColumn, kTimelinePx>& past,
              std::uint32_t ink, const Axis& a, const RectF& r);
// A deck's track, past and ahead, from its analysis: blue without rekordbox's colours, brighter ahead of now where it
// is still to come. `ahead` leaves the past out.
void trackWave(DrawList& dl, const HomeView& view, const ::gui::tokens::Palette& p, const TimelineView::Lane& l,
               const Axis& a, const RectF& r, bool ahead = false);
// The input deck's lane, when it is on the link.
const TimelineView::Lane* inputLane(const TimelineView& t);
// Whether the input's waveform is LINE IN up to now: while SAMPLING, or when its track has none
bool showsLineIn(const TimelineView::Lane* input);
// The input: LINE IN with the track only ahead of now, or its track alone
void inputWave(DrawList& dl, const HomeView& view, const ::gui::tokens::Palette& p, const TimelineView::Lane* input,
               const Axis& a, const RectF& r);
RectF rectOf(const Box& b);
inline constexpr float kWaveTagH = 15;
// A word over a waveform's left or right end: which sound it is, or what the DJ has to know of it
void waveTag(DrawList& dl, const UiContext& ctx, const RectF& r, Align side, std::string_view text,
             std::uint32_t colour);
// The take's rounds as it plays them, one after the other from `roundFrom`: each the part of the take its round reads.
// A round starts on a whole pixel, so its columns stay the same as it scrolls. `wave` is
// the whole take's, cell.overview or that of one of its stems.
void takeWave(DrawList& dl, const TakeCell& cell, std::span<const base::WaveColumn> wave, const RectF& r,
              float roundFrom, float pixelsPerRound, const WaveLook& look, float alpha);
} // namespace gui::home
