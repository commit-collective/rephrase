// The unit's power (freesp16 v2): the hardware mute is the panel frame's HardMute bit. The standby itself is the boot
// menu's: the app syncs, mutes the outputs and exits with the handoff (app/StandbyHandoff.h); the launcher unmounts
// the stick, then sends the panel the standby bit that its microcontroller takes as the answer to the POWER request.
#pragma once

#include "hal/System.h"

namespace platform::imx6
{
namespace io
{
class PanelLink;
}

class Imx6Power final : public hal::Power
{
public:
    explicit Imx6Power(io::PanelLink* panel) : panel_(panel) {}
    void muteOutputs(bool on) noexcept override;

private:
    io::PanelLink* panel_; // null: no panel link (panel=0)
};
} // namespace platform::imx6
