// Audio devices (freesp16 v2 hal/Audio.h): the SP-16's internal codecs (platform/imx6/audio/CodecGroup). The open
// device runs its own period thread (role Audio) and calls the AudioCallback once per period with de-interleaved
// float buffers.
//
// Thread annotations: [message] message/UI thread, [rt] the device's period thread, [any] any thread.
#pragma once

#include "base/Result.h"
#include "base/rt/LoadHistogram.h"

#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <vector>

namespace hal
{
class AnalogLoop;

// The audio periods the internal device takes, in frames: the settings offer only these
inline constexpr int kAudioPeriodChoices[] = {64, 128, 256, 512};
inline constexpr int kMinPeriodFrames = kAudioPeriodChoices[0], kMaxPeriodFrames = 2048;
inline constexpr int kMinPeriods = 2, kMaxPeriods = 8; // periods in the buffer

enum class SampleFormat : std::uint8_t
{
    S16,
    S24,     // 24 bits in 32 (low-aligned)
    S24_3LE, // packed 3 bytes
    S32,
    F32,
};

// One rate and the channel counts the device offers at it.
struct RateLayout
{
    double rate = 44100.0;
    int inputChannels = 0;
    int outputChannels = 0;
    std::vector<SampleFormat> formats;
};

struct AudioDeviceInfo
{
    std::string id;   // "default" (= "int"): the internal codecs
    std::string name; // shown to the user
    std::vector<RateLayout> layouts;
};

struct AudioRequest
{
    std::string id;
    double rate = 44100.0;
    int periodFrames = 256;
    int periods = 3;
    int inputChannels = -1; // −1 = all the device has at that rate
    int outputChannels = -1;
};

// What was actually opened.
struct AudioFormat
{
    double rate = 44100.0;
    int periodFrames = 256;
    int periods = 3;
    int inputChannels = 0;
    int outputChannels = 0;
    SampleFormat format = SampleFormat::F32;
};

struct ChannelInfo
{
    std::string name; // "MAIN L", "OUT 3", "LINE IN L"
};

// One period of audio, de-interleaved.
struct AudioIO
{
    std::span<const float* const> inputs; // inputChannels pointers, `frames` samples each
    std::span<float* const> outputs;      // outputChannels pointers; the callback writes every sample
    int frames = 0;
    std::uint64_t periodIndex = 0; // periods since start
    std::int64_t wakeNs = 0;       // monotonic time the period thread woke for this period (DLL input)
};

class AudioCallback
{
public:
    virtual ~AudioCallback() = default;
    virtual void prepare(const AudioFormat& format) = 0;  // [message] before start
    virtual void process(const AudioIO& io) noexcept = 0; // [rt]
    virtual void stopped() noexcept {}                    // [rt] or [message]: the device stopped (an error)
};

struct AudioStats
{
    std::uint64_t periods = 0;
    std::uint64_t xruns = 0;
    std::int64_t outputLatencyFrames = 0; // device queue + converter, as the device reports it
    std::int64_t inputLatencyFrames = 0;
    float load = 0.0f;             // fraction of the period spent in process()
    std::uint64_t auxDrops = 0;    // periods a secondary stream (PHONES, FILTER SEND) could not take
    std::uint64_t captureGaps = 0; // periods an input delivered silence (an overrun, a late read)
    std::uint64_t errors = 0;      // write or restart errors other than xruns
    int lastError = 0;             // the last error of the main stream, a negative errno (0 = none)
};

class AudioDevice
{
public:
    virtual ~AudioDevice() = default;
    virtual const AudioDeviceInfo& info() const noexcept = 0;          // [any]
    virtual const AudioFormat& format() const noexcept = 0;            // [any]
    virtual std::span<const ChannelInfo> inputs() const noexcept = 0;  // [any]
    virtual std::span<const ChannelInfo> outputs() const noexcept = 0; // [any]
    virtual base::Result<void> start(AudioCallback& callback) = 0;     // [message]
    virtual void stop() = 0;                                           // [message] joins the period thread
    virtual AudioStats stats() const noexcept = 0;                     // [any]
    virtual bool lost() const noexcept = 0;                            // [any] a fatal error
    virtual AnalogLoop* analogLoop() noexcept { return nullptr; }      // the unit's filter loop
    virtual std::string describe() const { return {}; }                // [any] the streams, for the log
    // [message] For the log once a minute: the peak handed to each output since the last call, and the streams' state.
    virtual std::string watch() noexcept { return {}; }
    // [UI] How long each period's whole work took since the last call, from the capture to the MAIN write and as a
    // share of the period. Empty where the device does not measure it.
    virtual base::rt::LoadHistogram::Spread takePeriodSpread() noexcept { return {}; }
};

class AudioSystem
{
public:
    virtual ~AudioSystem() = default;
    virtual std::vector<AudioDeviceInfo> list() = 0;                                          // [message]
    virtual base::Result<std::unique_ptr<AudioDevice>> open(const AudioRequest& request) = 0; // [message]
};

// The unit's analog filter send/return switches and CV.
class AnalogLoop
{
public:
    virtual ~AnalogLoop() = default;
    virtual void setRouting(bool viaFilter) = 0;
    virtual void setLimiter(bool on) = 0;
    virtual void setHighpassCv(std::uint16_t value12bit) = 0;
};
} // namespace hal
