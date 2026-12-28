// Physical input (freesp16 v2 hal/Input.h): the LCD touch screen, the panel (pads with velocity and pressure, keys,
// encoders, absolute knobs) and the touch strip. Devices own their reader threads and hand events over through
// lock-free queues; pop() is called on the UI thread. Pad hits additionally go straight to the audio engine through
// TriggerSink from the panel's reader thread (the < 1 ms latency path).
#pragma once

#include "base/Result.h"
#include "base/Types.h"
#include "hal/Controls.h"

#include <cstdint>
#include <optional>

namespace hal
{
struct TouchEvent
{
    enum class Kind : std::uint8_t
    {
        Down,
        Move,
        Up,
    };
    Kind kind = Kind::Down;
    int x = 0, y = 0; // logical screen coordinates (800 × 480 space)
    int finger = 0;
    std::int64_t timeNs = 0;
};

struct TouchCalibration
{
    // Affine map raw → logical: x' = a·x + b·y + c, y' = d·x + e·y + f.
    float a = 1, b = 0, c = 0, d = 0, e = 1, f = 0;
};

class TouchInput
{
public:
    virtual ~TouchInput() = default;
    virtual bool pop(TouchEvent& out) noexcept = 0; // [ui]
    virtual void setCalibration(const TouchCalibration&) {}
    // The raw → logical map in use (TOUCH PANEL CALIBRATION corrects it); none = this touch input has none. [ui]
    virtual std::optional<TouchCalibration> calibration() const { return std::nullopt; }
};

// Pad hits for the engine, called from an input reader thread. [reader thread, real-time safe]
class TriggerSink
{
public:
    virtual ~TriggerSink() = default;
    virtual void padHit(base::PadIndex pad, int velocity, std::int64_t timeNs) noexcept = 0;
    virtual void padRelease(base::PadIndex pad, std::int64_t timeNs) noexcept = 0;
};

struct Rgb
{
    std::uint8_t r = 0, g = 0, b = 0;
    bool operator==(const Rgb&) const noexcept = default;
};

struct PanelCaps
{
    bool padPressure = false; // pads report pressure after the hit
    bool lamps = false;
    bool absoluteKnobs = false; // AFS knobs, MAIN VOLUME
    bool hardMute = false;
};

inline constexpr int kPanelBrightnessFull = 4; // Panel::setBrightness: 1 to 4

class Panel
{
public:
    virtual ~Panel() = default;
    virtual PanelCaps caps() const noexcept = 0;
    // Starts the device's reader thread. `triggers` may be null (no engine yet). [message]
    virtual base::Result<void> start(TriggerSink* triggers) = 0;
    virtual void stop() = 0;
    virtual bool pop(ControlEvent& out) noexcept = 0; // [ui]
    // Lamps are staged with setLamp and sent together by commitLamps. [ui]
    virtual void setLamp(Control, Rgb, std::uint8_t /*level*/) noexcept {}
    virtual void setBrightness(std::uint8_t /*step*/) noexcept {} // of the lamps without a level, staged too
    virtual void commitLamps() noexcept {}
    // Mutes the analog outputs in hardware (the unit) at once. [any]
    virtual void hardMute(bool /*on*/) noexcept {}
    // The control events lost since start, the queue being full. [ui]
    virtual long dropped() const noexcept { return 0; }
    // Times a held pad's reading dropped for a moment and came back, which was not taken for a second tap
    virtual long padDips() const noexcept { return 0; }
};

struct StripEvent
{
    bool contact = false;
    std::uint8_t position = 0; // 0…127
    std::int64_t timeNs = 0;
};

class Strip
{
public:
    virtual ~Strip() = default;
    virtual base::Result<void> start() = 0;
    virtual void stop() = 0;
    virtual bool pop(StripEvent& out) noexcept = 0; // [ui]
    virtual void setLeds(std::uint8_t /*mask*/) noexcept {}
};
} // namespace hal
