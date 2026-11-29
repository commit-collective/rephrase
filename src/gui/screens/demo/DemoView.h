// What the demo screen shows: a plain model the app fills once per frame (app/Demo.cpp) — the v2 widget contract
// (gui/core/Widget.h): components get props, never the synth or the MIDI ports.
#pragma once

#include <array>
#include <span>
#include <string>

namespace gui::demo
{
inline constexpr int kPorts = 6; // MAIN, OUT 3-4, 5-6, 7-8, PHONES, FILTER SEND (hal::OutputPort)

struct PadView
{
    bool held = false;
    int velocity = 0, pressure = 0, note = 48;
    double hitMs = -1e9;
};

struct MeterView
{
    float db[2] = {-120, -120}, peak[2] = {-120, -120}; // displayed level and held peak (dBFS)
};

struct KnobView
{
    float value = 0;      // 0…1 for the value track
    std::string text;     // "60", "SAW~", "250 ms"
    double touchedAt = -1e9;
};

struct DemoView
{
    // status row
    std::string event;    // the last control or MIDI event
    std::string diag;     // "IMX6 · GLES2 · 60 FPS · DSP 1.2%"
    bool playing = false, toneOn = false;
    double midiInAt = -1e9, midiOutAt = -1e9;
    // context bar
    std::string bpm, octave, tone, jack, seq;
    bool seqRunning = false;
    int scale = 0; // 0 PENT, 1 MAJ, 2 MIN, 3 CHR
    // body
    std::array<PadView, 16> pads {};
    int voices = 0;
    std::span<const float> scope;         // recent output samples, oldest first
    std::array<MeterView, kPorts> meters {};
    std::array<bool, kPorts> present {};  // the port is open on the codec
    int tonePort = -1;                    // the jack the test tone goes to, −1 = off
    // knob strip
    std::array<KnobView, 6> knobs {};
};
} // namespace gui::demo
