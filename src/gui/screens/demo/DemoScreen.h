// The demo screen in freesp16's design, on the v2 GUI layer: gui::Widget components that append to a DrawList on
// freesp16's 1280 × 768 lpx canvas, drawn by the GLES2 renderer (or the soft fallback) at 0.625 on the 800 × 480 LCD.
//
//   status row    APP TEMPLATE › DEMO · the last control or MIDI event · renderer, fps, DSP · IN OUT ● ▶
//   context bar   ↩ (quit) · BPM | OCTAVE · TONE | JACK · SEQUENCER · the four pad scales
//   body          4 × 4 pad tiles (13–16 top … 1–4 bottom, as on the unit) · OUTPUT scope · OUTPUTS meters per jack
//                 · MASTER meter
//   knob strip    SOUND: VOLUME, WAVE, ATTACK, RELEASE, CUTOFF, TONE (knobs 1–6)
//
// The screen only draws the DemoView and says what a touch point is (hit()); app/Demo.cpp does the rest. UI thread.
#pragma once

#include "gui/core/Widget.h"
#include "gui/screens/demo/DemoView.h"

#include <memory>
#include <string>
#include <vector>

namespace gui::demo
{
// What a touch at a canvas point is.
struct Target
{
    enum class Kind
    {
        None,
        Quit,   // ↩ (slot A)
        Bpm,    // slot B, left half
        Octave, // slot B, right half
        Tone,   // slot C, left half
        Jack,   // slot C, right half
        Sequencer,
        Scale,  // index = 0…3
        Pad,    // index = pad 0…15
    };
    Kind kind = Kind::None;
    int index = 0;
};

class DemoScreen
{
public:
    explicit DemoScreen(std::string appName); // the breadcrumb's first item, upper case
    ~DemoScreen();

    void build(DrawList& dl, const DemoView& view, const UiContext& ctx) const;
    Target hit(float xLpx, float yLpx) const;

private:
    std::string appName_;
    std::vector<std::unique_ptr<Widget>> widgets_;
    mutable const DemoView* view_ = nullptr; // the frame's model while build() runs; the widgets read it
};
} // namespace gui::demo
