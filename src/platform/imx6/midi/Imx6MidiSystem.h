// The unit's MIDI ports (freesp16 v2 platform/imx6/midi): the DIN sockets ("din", slot 0: snddinmidi raw MIDI + the
// /dev/din_midi realtime queue + the /proc/midi_through OUT/THRU switch), the USB-B gadget ("usb-b", slot 1, while the
// port is in MIDI mode) and every class-compliant USB MIDI device on the USB-A port (raw MIDI). Hot-plug: the kernel's
// sound uevents.
#pragma once

#include "hal/Midi.h"
#include "platform/imx6/system/Uevent.h"

#include <string>

namespace platform::imx6
{
class Imx6MidiSystem final : public hal::MidiSystem
{
public:
    Imx6MidiSystem() = default;
    std::vector<hal::MidiPortInfo> list() override;
    base::Result<std::unique_ptr<hal::MidiPort>> open(const std::string& id) override;
    int changeHandle() const noexcept override { return watch_.handle(); }
    std::uint64_t changeCount() noexcept override { return watch_.count(); }

private:
    sys::HotplugWatch watch_ {"sound"};
};
} // namespace platform::imx6
