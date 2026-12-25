// Records the arrangement (app/Arrangement.h) from what the pads do, and says what it does next as it plays. Beats are
// the clock's, counted by the caller: now is a number of beats that goes on, a bar at each multiple of 4.
//
// Recording compares the pads with how they were last seen, so whatever changed them is in it: a pad, a snapshot, an
// undo, a knob. Recorded while it plays, it is an overdub: from where it starts to where it stops, what the pads do
// takes the place of what was there, which they did too unless the DJ did otherwise.
//
// UI thread. Plain code, tested on the host (tests/arranger_test.cpp).
#pragma once

#include "app/Arrangement.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

namespace gui::home
{
struct ArrangerView;
}

namespace app
{
// How long before its beat a launch is asked of the engine, which then plays it on the beat
inline constexpr double kLaunchLeadBeats = 0.5;

class Arranger
{
public:
    // The pads now. One not settled yet (a switch waits, its take is still copied) is looked at again later.
    struct Live
    {
        Session pads{};
        std::uint32_t main = 0;                               // heard on MAIN, one bit each
        std::uint32_t settled = 0;                            // one bit each
        std::array<std::uint32_t, engine::kTakes> launches{}; // as the engine's TakeInfo counts them
    };
    // What the arrangement asks of the pads, one bit each
    struct Due
    {
        std::uint32_t launches = 0; // for the next beat
        std::uint32_t knobs = 0;    // now
        Session to{};               // those pads
        std::uint32_t main = 0;     // the launches on MAIN
        std::uint32_t fresh = 0;    // the launches of a round just recorded over: the DJ's own changes are in them
        std::uint32_t restarts = 0; // those of them from the top, even when the take is on MAIN already
        bool round = false;         // it started again from its first beat
        bool ended = false;         // it is over, and plays no more
    };

    explicit Arranger(AudioPool& pool) : pool_(pool) {}
    Arranger(const Arranger&) = delete;
    Arranger& operator=(const Arranger&) = delete;
    ~Arranger() { drop(0); }

    bool playing() const noexcept { return playing_; }
    bool recording() const noexcept { return recording_; }
    // Where it is, in beats from its start: below 0 until its first bar
    double at(double now) const noexcept { return now - start_; }

    // Plays from the next bar on
    void play(double now);
    void stop() noexcept { playing_ = false; }
    // Where `a` goes on once it took the place of the one playing
    void seek(const Arrangement& a, double now);
    // `ready`: the pads that can take a change, one bit each. Another one waits, and then gets the last of its changes.
    Due due(const Arrangement& a, double now, std::uint32_t ready);

    // Records from the bar now is in, or over `base` when that plays
    void record(const Arrangement* base, double now);
    void capture(double now, const Live& live);
    bool full() const noexcept { return events_.size() >= kArrangementEvents; }
    // What was recorded up to now, over `base` when it is an overdub: null when no pad was heard. The takes recorded
    // are held here until drop() or nextRound(), for the caller to hold its own first.
    std::shared_ptr<const Arrangement> recorded(const Arrangement* base, double now) const;
    // The same for an overdub that just went round, which goes on from the first beat
    std::shared_ptr<const Arrangement> recordedRound(const Arrangement& base) const;
    // The overdub goes on over `a`, which holds the round that just ended
    void nextRound(const Arrangement& a, double now, std::uint32_t sent);
    // Stops all and lets go of what was recorded
    void drop(std::uint32_t sent);
    // Stops recording alone, and lets go of the same
    void endRecording(std::uint32_t sent);

private:
    struct Seen
    {
        PadTake take;
        bool on = false;
        std::int64_t launches = -1; // -1: not looked at yet
    };
    std::shared_ptr<const Arrangement> merged(const Arrangement* base, double from, double to, double beats) const;
    void add(std::size_t pad, const Seen& now, bool restart, double beat);

    AudioPool& pool_;
    bool playing_ = false, recording_ = false, overdub_ = false;
    bool waits_ = false, waited_ = false; // a new recording begins at the bar of its first take on MAIN
    bool first_ = false;                  // the pads as they are when it starts to record are there from its first beat
    double start_ = 0;                    // the clock's beat of its first one
    double launchStart_ = 0;              // the same for the launches, which look ahead into the next round
    std::size_t nextLaunch_ = 0, nextKnob_ = 0;
    // A pad's change that is due, until the pad can take it, and the beat of the clock its last one was for
    struct Waiting
    {
        PadTake take;
        double beat = 0;
        bool on = false, launch = false, restart = false, there = false, fresh = false;
    };
    std::array<Waiting, engine::kTakes> waiting_{};
    std::array<double, engine::kTakes> sentFor_{};
    void restart(double start);
    void bring(const Arrangement& a, const Arrangement::Event& e, double start, bool fresh = false);
    void aim(const Arrangement& a, double now) noexcept; // the events still to come
    void bringFirstBeat(const Arrangement& a);
    void letGo(std::uint32_t sent);
    double from_ = 0; // an overdub: where it started
    double seen_ = 0; // recording: the furthest beat, as the clock may step back a little
    std::array<Seen, engine::kTakes> pads_{};
    std::vector<PadTake> takes_; // recorded, one reference each
    std::vector<Arrangement::Event> events_;
};

// The arrangement as the arranger's screen shows it: each pad's row, and where it is heard
void fillLanes(gui::home::ArrangerView& v, const Arrangement& a);
} // namespace app
