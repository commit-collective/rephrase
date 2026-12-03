// The home screen's behaviour: the player it follows on Pro DJ Link, the takes on the pads, the LINE IN meter's
// ballistics, quitting, and the lamps. UI thread.
//
//   SELECT (turn)    the player to follow: AUTO (the tempo master), then each player on the link by number
//   a pad            empty: arm a take, which starts on the deck's next boundary. Armed or recording: cancel it.
//                    Playing: send it to MAIN at its next line, or take it off. Again before the line: undone
//   SHIFT + a pad    empty: a retro take of the beats that just played. Holding a take: clear it
//   KNOB 1           INPUT: the deck the input follows, 1 to 4. Fires input.select for the MIDI mapping
//   KNOB 2           a take's length when the deck has no loop: 1, 2, 4, 8, 16 or 32 beats
//   KNOB 3           the boundaries: every beat, 2 beats, the bar, 2 bars or 4 bars
//   KNOB 4           where takes are cut, in ms (SHIFT: 10 ms a step), later when positive
//   PLAY             start on the followed deck's next bar (at once without beats), always synced, never MASTER.
//                    Again: stop at once
//   STOP             stop: takes on air are silent, takes held off air still play in the headphones
//   SHIFT + BACK     quit to the boot menu. POWER (handled by Main) is the boot menu's standby
//
// Pad lamps: off empty, white blinking armed, red recording, cyan in the headphones, green on air. A change waiting
// for its line blinks fast in the colour it goes to.
#pragma once

#include "gui/screens/home/HomeView.h"
#include "hal/Controls.h"
#include "surface/LampRules.h"

#include <array>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace engine
{
class Engine;
struct TakeEvent;
} // namespace engine

namespace prolink
{
class Link;
}

namespace app
{
struct TakeDefaults
{
    int lengthBeats = 4;
    int gridBeats = 4;
    int offsetMs = 0;
};

class Home
{
public:
    // `link` is null when the app is not on Pro DJ Link.
    Home(engine::Engine& engine, prolink::Link* link, TakeDefaults defaults);

    void control(const hal::ControlEvent& e, double nowMs);
    void frame(double nowMs); // once per frame: reads the engine and the link into the view, sends the deck's beats
    void lamps(surface::LampFrame& f) const;

    const gui::home::HomeView& view() const noexcept { return view_; }
    bool quitRequested() const noexcept { return quit_; }
    void setStatus(std::string status) { view_.status = std::move(status); }
    void notify(std::string text) { view_.note = std::move(text); }
    void setSystem(const gui::home::SystemView& s) { view_.system = s; }

    // The actions fired since the last call, for the MIDI mapping (midi/MidiMap.h): a name and a number.
    struct Action
    {
        std::string name;
        int arg = 0;
    };
    std::vector<Action> takeActions() { return std::exchange(actions_, {}); }

private:
    void pick(int steps);
    void selectInput(int steps);
    void setInput(int number);
    void readLink(double nowMs);
    void pad(int slot);
    void turn(int knob, int steps);
    void sendSettings();
    void fillEncoders();
    void sendGrid();
    void readTakes();
    void event(const engine::TakeEvent& e);
    float* buffer(int slot);

    engine::Engine& engine_;
    prolink::Link* link_;
    gui::home::HomeView view_;
    std::array<double, 2> peakAt_ {};
    double lastFrameMs_ = -1;
    int picked_ = 0; // the player picked with SELECT, 0 for AUTO
    bool shift_ = false, quit_ = false;
    std::vector<Action> actions_;

    // The followed deck's last beat, as the link thread heard it.
    struct Beats
    {
        bool valid = false;
        double beatMs = 0;
        int barBeat = 0;
        std::uint32_t trackBeat = 0;
        double bpm = 0;
        std::uint32_t loopBeats = 0, loopFirst = 0;
        bool operator== (const Beats&) const noexcept = default;
    };
    Beats beats_, sent_;
    bool sentOnce_ = false;
    std::array<std::vector<float>, 16> buffers_; // a take's frames, made the first time its pad is used
    std::array<bool, 16> hitsToLog_ {};          // a take just finished: log where its hits fall
};
} // namespace app
