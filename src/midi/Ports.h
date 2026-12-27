// MIDI in and out over the platform's ports (hal::MidiSystem: the unit's DIN sockets, the USB-B port and USB MIDI
// devices on the USB-A port).
//
//   in        every port with an input gets a reader thread (Role::MidiIn) that waits on its input handle, parses
//             the bytes (midi/Parser.h) and sends every message but SysEx to the UI, with the time it was read (a
//             lock-free queue drained by poll(). At 120 BPM it holds a clock for 20 seconds)
//   out       send() writes to the open outputs (the UI thread and the sync thread, app/MidiSync; non-blocking). What
//             one call sends stays together
//   hot-plug  refresh() (UI thread: at start and whenever the platform's change count moves, i.e. a sound card came or
//             went) opens new ports and drops vanished ones; the USB-B port is gone while the unit is in USB storage
//             mode
#pragma once

#include "base/os/Event.h"
#include "base/os/Thread.h"
#include "base/rt/MpscQueue.h"
#include "base/threads/ThreadMap.h"
#include "hal/Midi.h"

#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace midi
{
struct InMessage
{
    std::uint8_t bytes[3]{};
    std::uint8_t size = 0;
    std::uint8_t port = 0;   // index into Ports::names()
    std::int64_t timeNs = 0; // the monotonic clock's, when it was read
};

class Ports
{
public:
    Ports(hal::MidiSystem& system, const base::threads::ThreadMap& map);
    ~Ports();
    Ports(const Ports&) = delete;
    Ports& operator=(const Ports&) = delete;

    // UI thread: a hot-plug pass when something changed (always the first time); `log` gets one line per change.
    void refresh(std::vector<std::string>& log);
    void poll(std::vector<InMessage>& out);           // UI thread: the input since the last call
    void send(std::span<const std::uint8_t> message); // UI or sync thread: to every output
    void send(std::span<const std::uint8_t> message, std::string_view portId); // to that port's output, "" every one
    void stop();

    const std::vector<std::string>& names() const noexcept { return names_; } // every port seen, by index
    int inputCount() const noexcept;
    int outputCount() const noexcept;
    bool hasOutput(std::string_view portId) const noexcept; // empty: any

private:
    struct Port
    {
        hal::MidiPortInfo info;
        std::uint8_t index = 0;
        std::unique_ptr<hal::MidiPort> port;
        base::os::Thread reader;
        base::os::Event wake; // ends the reader
        std::atomic<bool> gone{false};
    };
    void read(Port& p) noexcept;
    std::uint8_t indexOf(const std::string& name);

    hal::MidiSystem& system_;
    const base::threads::ThreadMap& map_;
    std::vector<std::unique_ptr<Port>> ports_; // changed on the UI thread, under outMutex_
    std::mutex outMutex_;                      // send() against that and another send(), never held for long
    std::vector<std::string> names_;
    base::rt::MpscQueue<InMessage, 1024> toUi_; // reader threads → UI
    std::atomic<bool> stopping_{false};
    std::uint64_t seenChanges_ = ~std::uint64_t{0};
};
} // namespace midi
