// The audio engine. For now it plays nothing: every output gets silence, and LINE IN is only measured, so the screen
// can show that audio arrives. A deck on LINE IN is never passed through, or it would be heard twice.
//
// It is the audio device's hal::AudioCallback (the CodecGroup calls process() once per period on its real-time
// thread). The peaks and load figures are atomics the UI reads once per frame. The waveform's columns, the lowest and
// highest sample of each 10 ms of LINE IN, go to the UI through a lock-free queue. process() never allocates, locks
// or does I/O.
#pragma once

#include "base/rt/SpscQueue.h"
#include "hal/Audio.h"

#include <array>
#include <atomic>
#include <cstdint>

namespace engine
{
// The lowest and highest sample of LINE IN left [0] and right [1] over one column of the waveform.
struct WaveColumn
{
    std::array<float, 2> lo {}, hi {};
};

inline constexpr int kWaveColumnsPerSecond = 100;

class Engine final : public hal::AudioCallback
{
public:
    // The device's input channels that carry LINE IN left and right (-1 = none). Set before start. [message]
    void setLineIn(int left, int right) noexcept;
    bool hasLineIn() const noexcept { return lineIn_[0] >= 0; }

    // hal::AudioCallback
    void prepare(const hal::AudioFormat& format) override;
    void process(const hal::AudioIO& io) noexcept override;

    // LINE IN's highest absolute sample since the last call, channel 0 left, 1 right. [UI]
    float takeLineInPeak(int channel) noexcept { return peaks_[static_cast<std::size_t>(channel & 1)].exchange(0.0f); }
    float loadAverage() const noexcept { return loadAvg_.load(std::memory_order_relaxed); } // share of the period
    float takeLoadMax() noexcept { return loadMax_.exchange(0.0f); }
    // The next column of LINE IN's waveform, oldest first. False when none is waiting. [UI]
    bool popWaveColumn(WaveColumn& out) noexcept { return wave_.pop(out); }

private:
    std::array<int, 2> lineIn_ {-1, -1};
    double sampleRate_ = 44100.0;
    int waveFrames_ = 441; // frames in one column
    int waveFilled_ = 0;   // frames already in column_
    WaveColumn column_ {};
    base::rt::SpscQueue<WaveColumn, 256> wave_; // 2.5 s of columns. The UI takes them every frame
    std::array<std::atomic<float>, 2> peaks_ {};
    std::atomic<float> loadAvg_ {0}, loadMax_ {0};
};
} // namespace engine
