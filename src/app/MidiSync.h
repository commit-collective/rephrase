// Keeps the devices on the DIN output in time with MAIN (midi/SyncOut says how). A frame of the screen is too coarse
// for a clock, so a real-time thread of its own (Role::MidiOut) sleeps from pulse to pulse and asks the engine where
// MAIN is each time.
#pragma once

#include "base/os/Thread.h"
#include "base/threads/ThreadMap.h"

#include <atomic>
#include <cstdint>
#include <string_view>

namespace engine
{
class Engine;
}
namespace midi
{
class Ports;
}

namespace app
{
enum class MidiSyncMode : std::uint8_t
{
    Off,
    Clock, // the clock, start and stop
    Beats, // and the beats of MAIN's round
};

MidiSyncMode midiSyncMode(std::string_view value) noexcept; // of the setting midi_sync

class MidiSync
{
public:
    MidiSync(const base::threads::ThreadMap& map, const engine::Engine& engine, midi::Ports& ports, MidiSyncMode mode);
    ~MidiSync(); // sends the stop
    MidiSync(const MidiSync&) = delete;
    MidiSync& operator=(const MidiSync&) = delete;

    void setMode(MidiSyncMode mode) noexcept { mode_.store(mode, std::memory_order_relaxed); }

private:
    void run() noexcept;

    const engine::Engine& engine_;
    midi::Ports& ports_;
    std::atomic<MidiSyncMode> mode_;
    std::atomic<bool> quit_{false};
    base::os::Thread thread_;
};
} // namespace app
