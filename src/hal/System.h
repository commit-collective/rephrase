// Storage, power and system tuning (freesp16 v2 hal/System.h, trimmed to what the SP-16 template uses).
#pragma once

#include "base/Result.h"
#include "base/threads/ThreadMap.h"

#include <string>

namespace hal
{
struct StoragePaths
{
    std::string data;   // the app's data folder (the boot menu maps /root/data/<id> to <stick>/<id>-data/<id>/)
    std::string config; // machine settings (touch calibration)
    std::string cache;
    std::string logs;
    std::string temp;
};

class Storage
{
public:
    virtual ~Storage() = default;
    virtual StoragePaths paths() const = 0;
    // Flushes everything written so far to the media (before quitting or a standby).
    virtual void syncAll() noexcept {}
    // Closes the stick the program started from, so that it can be pulled, or opens it for writing again. Everything
    // on it can be read either way.
    virtual base::Result<void> setStickWritable(bool) { return base::Result<void>::failure("No stick", "no stick"); }
};

class Power
{
public:
    virtual ~Power() = default;
    // Silences every analog output at once (the panel frame's hardware mute; before a standby's exit, so the power
    // cut is silent). [any]
    virtual void muteOutputs(bool on) noexcept = 0;
};

struct TuningReport
{
    std::string text; // one line per step, for the log
    bool realtimeGranted = false;
    int realtimeLimit = 0; // highest FIFO priority available
};

class SystemTuning
{
public:
    virtual ~SystemTuning() = default;
    virtual base::threads::ThreadMap threadMap() const = 0;
    // Process-wide tuning before threads start (affinity widening, IRQ placement, memory locking …). The map passed
    // in may be adjusted (priorities fitted to what is granted).
    virtual TuningReport apply(base::threads::ThreadMap& map) = 0;
    virtual void restore() noexcept {}
};
} // namespace hal
