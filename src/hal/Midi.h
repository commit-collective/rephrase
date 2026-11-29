// MIDI ports (freesp16 v2 hal/Midi.h). A port is a byte stream: the midi/ module owns the reader threads and the
// parser. The platform only moves bytes, stamps arrivals and exposes the hardware's features (the DIN realtime queue
// and the OUT/THRU switch).
#pragma once

#include "base/Result.h"

#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <vector>

namespace hal
{
enum class MidiPortKind : std::uint8_t
{
    DinUart,   // the unit's DIN sockets
    UsbGadget, // the unit's USB-B port (g_midi)
    UsbHost,   // a class-compliant USB MIDI device on the USB-A port
};

struct MidiPortInfo
{
    std::string id;   // stable key ("din", "usb-b", "raw:hw:CARD=<id>,DEV=0,SUBDEV=0")
    std::string name; // shown to the user
    MidiPortKind kind = MidiPortKind::UsbHost;
    bool input = false;
    bool output = false;
    int fixedSlot = -1;       // the manual's ports: 0 = DIN, 1 = USB-B (the unit); −1 = none
    bool hardwareThru = false; // OUT socket can be switched to THRU in hardware
    bool realtimeQueue = false; // realtime bytes can jump the output queue
    int bytesPerSecond = 0;   // 3125 for DIN; 0 = no limit known
};

class MidiPort
{
public:
    virtual ~MidiPort() = default;
    virtual const MidiPortInfo& info() const noexcept = 0;
    // A pollable handle readable when input bytes are waiting (−1 if the port has no input). [any]
    virtual int inputHandle() const noexcept = 0;
    // Non-blocking read of raw bytes; `timeNs` = monotonic arrival time of the first byte. Returns bytes read
    // (0 = nothing, −1 = the port is gone). [the reader thread]
    virtual int read(std::span<std::uint8_t> buffer, std::int64_t& timeNs) noexcept = 0;
    // Non-blocking write; returns the bytes accepted (may be fewer), −1 = the port is gone. [the writer thread]
    virtual int write(std::span<const std::uint8_t> bytes) noexcept = 0;
    // A pollable handle writable when the port accepts more output (−1 = always writable). [any]
    virtual int outputHandle() const noexcept { return -1; }
    // One realtime byte (F8 FA FB FC FE FF) ahead of queued bytes where the hardware allows, else a normal write.
    virtual bool writeRealtime(std::uint8_t byte) noexcept { return write({&byte, 1}) == 1; }
    virtual bool setHardwareThru(bool /*on*/) { return false; }
    virtual bool lost() const noexcept = 0;
};

class MidiSystem
{
public:
    virtual ~MidiSystem() = default;
    virtual std::vector<MidiPortInfo> list() = 0;                                       // [message]
    virtual base::Result<std::unique_ptr<MidiPort>> open(const std::string& id) = 0;   // [message]
    virtual int changeHandle() const noexcept { return -1; }
    virtual std::uint64_t changeCount() noexcept { return 0; }
};
} // namespace hal
