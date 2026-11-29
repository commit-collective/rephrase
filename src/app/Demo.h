// The demo's behaviour: what every control, touch and MIDI message does, the model the screen draws
// (gui/screens/demo/DemoView.h) and the panel's lamps. UI thread.
//
//   pads          play the synth (the panel's reader thread already sent the hit: hal::TriggerSink); MIDI note on/off
//                 out; the pressure bends the voice; the tile shows velocity and pressure
//   knobs 1–6     VOLUME, WAVE, ATTACK, RELEASE, CUTOFF, TONE (SHIFT: TONE in 1/10 semitones)
//   selector      the test tone's jack (SHIFT: left / right / both); push: the test tone on / off
//   PLAY / STOP   the sequencer (STOP also silences the tone and every voice)
//   step keys     the sequencer's steps; BAR 1–4: 90, 120, 140, 174 BPM
//   pad modes     the pads' scale: TRACK pentatonic, MUTE major, SLICE minor, SCALE chromatic; SCENE / PATTERN: octave
//   strip         pitch bend while touched
//   SHIFT + BACK  quit (as ↩ on the screen); POWER: the boot menu's standby
//   the screen    the tiles play (velocity 100), the context bar's items act like the keys they stand for
#pragma once

#include "gui/screens/demo/DemoScreen.h"
#include "gui/screens/demo/DemoView.h"
#include "hal/Controls.h"
#include "hal/Input.h"
#include "midi/Ports.h"
#include "surface/LampRules.h"

#include <array>
#include <string>
#include <vector>

namespace engine
{
class Synth;
}

namespace app
{
class Demo
{
public:
    Demo(engine::Synth& synth, midi::Ports* midi, const gui::demo::DemoScreen& screen, std::string status);

    void control(const hal::ControlEvent& e, double nowMs);
    void touch(const hal::TouchEvent& t, double nowMs);
    void midiIn(const midi::InMessage& m, double nowMs);
    // Once per frame: the model the screen draws. `fps` for the status row.
    void frame(double nowMs, float fps);
    void lamps(surface::LampFrame& f) const;

    const gui::demo::DemoView& view() const noexcept { return view_; }
    bool quitRequested() const noexcept { return quit_; }
    void setStatus(std::string status) { status_ = std::move(status); }
    void notify(std::string text) { view_.event = std::move(text); } // the status row's event slot

private:
    struct Meter
    {
        float db[2] = {-120, -120}, peak[2] = {-120, -120};
        double peakAt[2] = {0, 0};
        void update(const float linear[2], double nowMs, float dtS) noexcept;
    };

    void setScale(int scale);
    void padDown(int pad0, int velocity, double nowMs, bool trigger);
    void padUp(int pad0, double nowMs, bool trigger);
    void tap(const gui::demo::Target& t);
    void sendMidi(std::uint8_t status, std::uint8_t a, std::uint8_t b, double nowMs);

    engine::Synth& synth_;
    midi::Ports* midi_;
    const gui::demo::DemoScreen& screen_;
    std::string status_; // "IMX6 · GLES2"
    gui::demo::DemoView view_;
    std::array<Meter, gui::demo::kPorts> meters_ {};
    std::vector<float> scope_;
    int scale_ = 0, octave_ = 0, bpmPreset_ = 1, touchPad_ = -1, strip_ = -1;
    bool shift_ = false, quit_ = false;
    double lastFrameMs_ = 0;
};
} // namespace app
