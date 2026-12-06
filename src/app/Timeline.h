// The timeline's contents (gui::home::TimelineView): where the master's bars fall around now, the input's loudness in
// the past, and the takes as clips. Plain code with the time passed in, tested on the host (tests/timeline_test.cpp).
#pragma once

#include "app/PadPage.h"
#include "engine/Scheduler.h"
#include "gui/screens/home/HomeView.h"
#include "link/Analysis.h"

#include <array>
#include <vector>

namespace app
{
// The input's loudness: a column every 10 ms (engine::kWaveColumnsPerSecond), the newest last.
class PeakHistory
{
public:
    static constexpr int kColumns = 6000; // a minute: 16 bars at 64 BPM
    static constexpr double kColumnMs = 10;
    void push(float peak) noexcept;
    // The loudest of the columns from `newer` to `older` columns ago, 0 for what is not held.
    float loudest(int newer, int older) const noexcept;

private:
    std::array<float, kColumns> columns_ {};
    int next_ = 0, held_ = 0;
};

// The master's last beat, on the UI's clock.
struct MasterClock
{
    bool valid = false;
    double beatMs = 0; // when its last beat came
    int barBeat = 0;   // that beat's place in the bar, 1 to 4
    double bpm = 0;
};

// Where a take was cut, on the UI's clock. -1 when not known.
struct CutMarks
{
    double startMs = -1, endMs = -1;
};

// A deck on the link, for its lane.
struct DeckClock
{
    int number = 0; // 0: not on the link
    MasterClock clock;
    bool master = false, input = false, playing = false, onAir = false;
    std::array<char, 21> model {};
    // Its track's waveform (link/Analysis.h) and where it is in it at nowMs, in ms of the track (negative: not known).
    // `rate` is the track's ms in a ms of time: 1 plus its pitch.
    const prolink::TrackWave* wave = nullptr;
    double positionMs = -1, rate = 1;
};

struct TimelineInput
{
    double nowMs = 0;
    const PeakHistory* output = nullptr; // what Rephrase played on MAIN
    int widthPx = gui::home::kTimelinePx;
    MasterClock master;
    double clockBpm = engine::ClockTempo::kStartBpm; // the project clock's tempo, the launches': the scale without the master
    std::array<DeckClock, 4> decks {};
    int backBars = 4, aheadBars = 4;
    const PeakHistory* history = nullptr;
    const gui::home::TakesView* takes = nullptr; // by slot
    PadPage page;                                // the pads' slots: a row for each pad, as the touch finds it
    gui::home::TransportView transport;
    std::array<CutMarks, 16> cuts {};
    CutMarks retro;                         // what a retro take would take now, -1 when none would be
    struct Switch
    {
        double ms = -1;
        int deck = 0;
    };
    std::array<Switch, gui::home::TimelineView::kMaxSwitches> switches {}; // where the input changed deck
};

void fillTimeline(gui::home::TimelineView& v, const TimelineInput& in);
} // namespace app
