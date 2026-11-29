// The platform: everything the program needs from the machine it runs on (freesp16 v2 hal/Platform.h). The template
// has exactly one implementation, the SP-16's i.MX6 board (platform/imx6); app/ creates it with hal::createPlatform().
// The devices a setting can switch off (panel=0, strip=0) return null.
#pragma once

#include "hal/Audio.h"
#include "hal/Board.h"
#include "hal/Clock.h"
#include "hal/Display.h"
#include "hal/Input.h"
#include "hal/Midi.h"
#include "hal/System.h"

#include <map>
#include <memory>
#include <string>

namespace hal
{
// key=value settings the platform reads (<id>.conf on the stick, the environment, the command line).
using PlatformSettings = std::map<std::string, std::string>;

class Platform
{
public:
    virtual ~Platform() = default;

    virtual std::string describe() const = 0; // one line for the log
    virtual const BoardProfile& board() const noexcept = 0;

    virtual Clock& clock() noexcept = 0;
    virtual AudioSystem& audio() noexcept = 0;
    virtual MidiSystem& midi() noexcept = 0;
    virtual Storage& storage() noexcept = 0;
    virtual Power& power() noexcept = 0;
    virtual SystemTuning& tuning() noexcept = 0;
    // The thread map every thread of the program is spawned with, the platform's own device threads included. Starts
    // as tuning().threadMap(); app/ passes it to tuning().apply() once before any thread starts.
    virtual base::threads::ThreadMap& threadMap() noexcept = 0;
    virtual Display* display() noexcept = 0;
    virtual TouchInput* touch() noexcept = 0;
    virtual Panel* panel() noexcept = 0;
    virtual Strip* strip() noexcept = 0;
};

base::Result<std::unique_ptr<Platform>> createPlatform(const PlatformSettings& settings);
} // namespace hal
