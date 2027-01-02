// The timeline's contents (gui::home::TimelineView): where the master's bars fall around now, the input's waveform in
// the past, and the takes as clips. Plain code with the time passed in, tested on the host (tests/timeline_test.cpp).
#pragma once

#include "app/PadPage.h"
#include "base/WaveColumn.h"
#include "engine/Scheduler.h"
#include "engine/WaveSplitter.h"
#include "gui/screens/home/HomeView.h"
#include "link/Analysis.h"

#include <array>
#include <cstdint>
#include <vector>

namespace app
{
// The last minute of a waveform, LINE IN's or MAIN's. Its columns are counted from the first one ever added, so a
// column keeps its number while the waveform scrolls.
class WaveHistory
{
public:
    static constexpr int kColumns = 60 * engine::kWaveColumnsPerSecond; // a minute: 16 bars at 64 BPM
    static constexpr double kColumnMs = 1000.0 / engine::kWaveColumnsPerSecond;
    void push(const base::WaveColumn& c) noexcept;
    void clear() noexcept { count_ = 0; }
    std::int64_t count() const noexcept { return count_; }
    // The loudest of the columns `from` up to `to`, silence for what is not held.
    base::WaveColumn loudest(std::int64_t from, std::int64_t to) const noexcept;

private:
    std::array<base::WaveColumn, kColumns> columns_{};
    std::int64_t count_ = 0;
};

// The master's last beat, on the UI's clock.
struct MasterClock
{
    bool valid = false;
    double beatMs = 0; // when its last beat came
    int barBeat = 0;   // that beat's place in the bar, 1 to 4
    double bpm = 0;
};

// The loop a deck is in, in beats of its track. 0 for what is not known.
struct DeckLoop
{
    std::uint32_t trackBeat = 0; // its last beat's
    std::uint32_t beats = 0, first = 0;
};
// A stretch in beats from now, none when empty
struct BeatSpan
{
    double from = 0, to = 0;
};
// Where that loop is, in the deck's own beats. Empty without one, or when its place is not known.
BeatSpan loopFromNow(const MasterClock& clock, const DeckLoop& loop, double nowMs) noexcept;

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
    DeckLoop loop;
    bool master = false, input = false, playing = false, onAir = false;
    std::array<char, 21> model{};
    // Its track's waveform (link/Analysis.h) and where it is in it at nowMs, in ms of the track (negative: not known).
    // `rate` is the track's ms in a ms of time: 1 plus its pitch.
    const prolink::TrackWave* wave = nullptr;
    double positionMs = -1, rate = 1;
};

struct TimelineInput
{
    double nowMs = 0;
    const WaveHistory* output = nullptr;             // what Rephrase played on MAIN
    gui::home::Frame frame = gui::home::Frame::Grid; // the one shown: only what it draws is made
    int widthPx = gui::home::kTimelinePx;
    MasterClock master;
    double clockBpm =
        engine::ClockTempo::kStartBpm; // the project clock's tempo, the launches': the scale without the master
    std::array<DeckClock, 4> decks{};
    int backBars = 4, aheadBars = 4;
    const WaveHistory* history = nullptr;
    const gui::home::TakesView* takes = nullptr; // by slot
    PadPage page;                                // the pads' slots: a row for each pad, as the touch finds it
    gui::home::TransportView transport;
    std::array<CutMarks, 16> cuts{};
    CutMarks retro; // what a retro take would take now, -1 when none would be
    struct Switch
    {
        double ms = -1;
        int deck = 0;
    };
    std::array<Switch, gui::home::TimelineView::kMaxSwitches> switches{}; // where the input changed deck
};

void fillTimeline(gui::home::TimelineView& v, const TimelineInput& in);
} // namespace app
