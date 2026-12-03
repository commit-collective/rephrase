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
}

void Engine::process(const hal::AudioIO& io) noexcept
{
    const auto t0 = base::os::monotonicNs();
    for (int c = 0; c < 2; ++c)
    {
        const int ch = lineIn_[static_cast<std::size_t>(c)];
        if (ch < 0 || ch >= static_cast<int>(io.inputs.size()) || io.inputs[static_cast<std::size_t>(ch)] == nullptr)
            continue;
        const float* in = io.inputs[static_cast<std::size_t>(ch)];
        float peak = 0;
        for (int i = 0; i < io.frames; ++i)
            peak = std::max(peak, std::fabs(in[i]));
        raise(peaks_[static_cast<std::size_t>(c)], peak);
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
