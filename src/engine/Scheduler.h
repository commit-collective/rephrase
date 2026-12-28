// The project clock and the quantized launches and stops that fall on its bars. Plain code, run by the audio thread
// with the frames passed in, tested on the host (tests/scheduler_test.cpp).
//
// The clock's source is the master deck's beats on Pro DJ Link for now. Its tempo follows ClockTempo's rule. Without
// the source's beats there are no bars: a launch or a stop falls at once. The timeline keeps its scale by the same
// rule from the same source (app/Home), with or without the audio running, so what it draws and when a take launches
// agree.
//
// A request belongs to a pad's slot, not to a take: a pad's new take that replaces its old one keeps what the old one
// was asked to do.
#pragma once

#include "engine/BeatGrid.h"

#include <array>
#include <cmath>
#include <cstdint>

namespace engine
{
inline constexpr int kTakes = 16; // the pads' slots

// The project clock's tempo: its source's, kept when the source stops, and kStartBpm until a source first gives one
class ClockTempo
{
public:
    static constexpr double kStartBpm = 120;
    void update(bool valid, double bpm) noexcept
    {
        if (valid && bpm > 0)
            bpm_ = bpm;
    }
    double bpm() const noexcept { return bpm_; }

private:
    double bpm_ = kStartBpm;
};

class Scheduler
{
public:
    void setRate(double rate) noexcept { rate_ = rate; }
    // LAUNCH QUANTIZE: where launches, stops and switches fall, as startsTake counts the beats (1, 4, 8 or 16)
    void setLaunchBeats(int beats) noexcept { launchBeats_ = beats; }
    // The source's beats
    void setClock(const Grid& g) noexcept;
    const Grid& clock() const noexcept { return clock_; }
    bool hasBars() const noexcept { return clock_.valid; }
    double bpm() const noexcept { return tempo_.bpm(); }

    // Asked at the output frame `from`: on the clock's first bar at or after it. `beats` other than 0 takes the place
    // of LAUNCH QUANTIZE for this one.
    void requestLaunch(int slot, double from, int beats = 0) noexcept
    {
        launch_[index(slot)] = {true, from, clock_.packetNs, beats};
    }
    void requestStop(int slot, double from, int beats = 0) noexcept
    {
        stop_[index(slot)] = {true, from, clock_.packetNs, beats};
    }
    void requestSwitch(int slot, double from, int beats = 0) noexcept
    {
        switch_[index(slot)] = {true, from, clock_.packetNs, beats};
    }
    void cancelLaunch(int slot) noexcept { launch_[index(slot)].pending = false; }
    void cancelSwitch(int slot) noexcept { switch_[index(slot)].pending = false; }
    bool switching(int slot) const noexcept { return switch_[index(slot)].pending; }
    void cancelStop(int slot) noexcept { stop_[index(slot)].pending = false; }
    bool launching(int slot) const noexcept { return launch_[index(slot)].pending; }
    bool stopping(int slot) const noexcept { return stop_[index(slot)].pending; }
    // The frame a launch or a stop falls on, for a period from `base`. One that would fall before `base` was asked of
    // another master, or before the bars went: it falls on the next bar from `base`, or at `base` without bars.
    std::int64_t launchAt(int slot, std::uint64_t base) noexcept { return std::llround(launchBar(slot, base)); }
    std::int64_t stopAt(int slot, std::uint64_t base) noexcept { return std::llround(due(stop_[index(slot)], base)); }
    std::int64_t switchAt(int slot, std::uint64_t base) noexcept
    {
        return std::llround(due(switch_[index(slot)], base));
    }
    // A drop (app/DropGate.h), on the launch boundary the pads that go with it fall on
    void requestDrop(double from) noexcept { drop_ = {true, from, clock_.packetNs, 0}; }
    void cancelDrop() noexcept { drop_.pending = false; }
    bool dropping() const noexcept { return drop_.pending; }
    std::int64_t dropAt(std::uint64_t base) noexcept { return std::llround(due(drop_, base)); }
    // MAIN's loop changes there (engine/Looper.h), with a snapshot, a drop or a STOP
    void requestLoop(double from, int beats = 0) noexcept { loop_ = {true, from, clock_.packetNs, beats}; }
    void cancelLoop() noexcept { loop_.pending = false; }
    bool looping() const noexcept { return loop_.pending; }
    std::int64_t loopAt(std::uint64_t base) noexcept { return std::llround(due(loop_, base)); }
    // The cue ends there (engine/Engine.h)
    void requestCueEnd(double from) noexcept { cueEnd_ = {true, from, clock_.packetNs, 0}; }
    void cancelCueEnd() noexcept { cueEnd_.pending = false; }
    bool cueEnding() const noexcept { return cueEnd_.pending; }
    std::int64_t cueEndAt(std::uint64_t base) noexcept { return std::llround(due(cueEnd_, base)); }
    double beatsToCueEnd(double at) const noexcept { return beatsTo(cueEnd_, at); }
    // The loop alone ends there, the round going on
    void requestLoopEnd(double from) noexcept { loopEnd_ = {true, from, clock_.packetNs, 0}; }
    void cancelLoopEnd() noexcept { loopEnd_.pending = false; }
    bool loopEnding() const noexcept { return loopEnd_.pending; }
    std::int64_t loopEndAt(std::uint64_t base) noexcept { return std::llround(due(loopEnd_, base)); }
    double beatsToLoopEnd(double at) const noexcept { return beatsTo(loopEnd_, at); }
    // A launch on the bar the switch falls on, asked as the switch was
    void launchOnSwitch(int slot) noexcept { launch_[index(slot)] = switch_[index(slot)]; }
    // The bar a launch falls on, to the fraction of a frame: launchAt rounded it to the frame it starts at
    double launchBar(int slot, std::uint64_t base) noexcept { return due(launch_[index(slot)], base); }
    // Clock beats from the output frame `at` to a launch, -1 without the clock's tempo
    double beatsToLaunch(int slot, double at) const noexcept { return beatsTo(launch_[index(slot)], at); }
    double beatsToSwitch(int slot, double at) const noexcept { return beatsTo(switch_[index(slot)], at); }

    // The clock's first launch boundary (a bar by default) at or after `frame`, asked when its anchor was the packet
    // `packetNs`. `frame` itself without bars. `beats` other than 0 takes the place of LAUNCH QUANTIZE.
    double nextBar(double frame, std::int64_t packetNs, int beats = 0) const noexcept;

private:
    struct Request
    {
        bool pending = false;
        double from = 0;
        std::int64_t packet = 0; // the clock's anchor when it was asked
        int beats = 0;           // where it falls, 0 for LAUNCH QUANTIZE
    };
    static std::size_t index(int slot) noexcept { return static_cast<std::size_t>(slot) % kTakes; }
    double due(Request& r, std::uint64_t base) const noexcept;
    double beatsTo(const Request& r, double at) const noexcept;

    Grid clock_;
    ClockTempo tempo_;
    double rate_ = 44100.0;
    int launchBeats_ = 4; // the bar
    std::array<Request, kTakes> launch_{}, stop_{}, switch_{};
    Request drop_{}, loop_{}, loopEnd_{}, cueEnd_{};
};
} // namespace engine
