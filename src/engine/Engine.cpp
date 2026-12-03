#include "engine/Engine.h"

#include "base/os/Time.h"

#include <algorithm>
#include <cmath>

namespace engine
{
namespace
{
void raise(std::atomic<float>& peak, float value) noexcept
{
    if (value > peak.load(std::memory_order_relaxed))
        peak.store(value, std::memory_order_relaxed);
}
} // namespace

void Engine::setLineIn(int left, int right) noexcept
{
    lineIn_ = {left, right < 0 ? left : right};
}

void Engine::prepare(const hal::AudioFormat& format)
{
    sampleRate_ = format.rate > 0 ? format.rate : 44100.0;
    waveFrames_ = std::max(1, static_cast<int>(sampleRate_ / kWaveColumnsPerSecond + 0.5));
    waveFilled_ = 0;
    column_ = {};
}

void Engine::process(const hal::AudioIO& io) noexcept
{
    const auto t0 = base::os::monotonicNs();
    std::array<const float*, 2> in {};
    for (std::size_t c = 0; c < 2; ++c)
    {
        const int ch = lineIn_[c];
        if (ch >= 0 && ch < static_cast<int>(io.inputs.size()))
            in[c] = io.inputs[static_cast<std::size_t>(ch)];
    }
    if (in[0] != nullptr || in[1] != nullptr)
    {
        // The period in runs that end where a column ends. Each run widens the column's range and the meter's peak.
        std::array<float, 2> peak {};
        for (int i = 0; i < io.frames;)
        {
            const int n = std::min(io.frames - i, waveFrames_ - waveFilled_);
            for (std::size_t c = 0; c < 2; ++c)
            {
                if (in[c] == nullptr)
                    continue;
                float lo = column_.lo[c], hi = column_.hi[c];
                for (const float* s = in[c] + i; s != in[c] + i + n; ++s)
                {
                    lo = std::min(lo, *s);
                    hi = std::max(hi, *s);
                }
                column_.lo[c] = lo;
                column_.hi[c] = hi;
                peak[c] = std::max(peak[c], std::max(hi, -lo));
            }
            i += n;
            waveFilled_ += n;
            if (waveFilled_ >= waveFrames_)
            {
                (void) wave_.push(column_); // full only when the UI stalls: the column is dropped
                column_ = {};
                waveFilled_ = 0;
            }
        }
        for (std::size_t c = 0; c < 2; ++c)
            if (in[c] != nullptr)
                raise(peaks_[c], peak[c]);
    }
    for (float* out : io.outputs) // the callback writes every sample: silence everywhere
        if (out != nullptr)
            std::fill(out, out + io.frames, 0.0f);
    if (io.frames > 0)
    {
        const auto load = static_cast<float>(static_cast<double>(base::os::monotonicNs() - t0) * 1e-9 * sampleRate_ /
                                             io.frames);
        loadAvg_.store(loadAvg_.load(std::memory_order_relaxed) * 0.99f + load * 0.01f, std::memory_order_relaxed);
        raise(loadMax_, load);
    }
}
} // namespace engine
