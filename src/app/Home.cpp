#include "app/Home.h"

#include "engine/Engine.h"
#include "gui/theme/Theme.h"

#include <algorithm>
#include <cmath>

namespace app
{
namespace
{
float toDb(float linear) noexcept
{
    return linear > 1e-6f ? 20.0f * std::log10(linear) : gui::home::kSilentDb;
}
} // namespace

Home::Home(engine::Engine& engine) : engine_(engine)
{
    view_.name = APP_DISPLAY_NAME;
    view_.version = APP_VERSION;
}

void Home::control(const hal::ControlEvent& e, double nowMs)
{
    (void) nowMs;
    using K = hal::ControlEvent::Kind;
    if (e.control == hal::Control::Shift && (e.kind == K::Press || e.kind == K::Release))
        shift_ = e.kind == K::Press;
    else if (e.control == hal::Control::Back && e.kind == K::Press && shift_)
        quit_ = true;
}

void Home::frame(double nowMs)
{
    namespace tk = gui::tokens;
    const float dtS = lastFrameMs_ < 0 ? 0.0f : static_cast<float>((nowMs - lastFrameMs_) / 1000.0);
    lastFrameMs_ = nowMs;
    view_.lineIn = engine_.hasLineIn();
    auto& wave = view_.wave;
    for (engine::WaveColumn c; engine_.popWaveColumn(c);)
    {
        for (std::size_t ch = 0; ch < 2; ++ch)
            wave.columns[ch][static_cast<std::size_t>(wave.next)] = {c.lo[ch], c.hi[ch]};
        wave.next = (wave.next + 1) % gui::home::kWaveColumns;
    }
    // Instant attack, a fall of 20 dB per meter-release. The peak holds for peak-hold, then follows the level.
    const float fallDb = dtS * 20.0f * 1000.0f / static_cast<float>(tk::motionMeterReleaseMs);
    for (int ch = 0; ch < 2; ++ch)
    {
        auto& level = view_.lineInLevel[static_cast<std::size_t>(ch)];
        const float now = toDb(engine_.takeLineInPeak(ch));
        level.db = std::max(now, level.db - fallDb);
        if (level.db < -90.0f)
            level.db = gui::home::kSilentDb;
        auto& at = peakAt_[static_cast<std::size_t>(ch)];
        if (now >= level.peakDb)
        {
            level.peakDb = now;
            at = nowMs;
        }
        else if (nowMs - at > tk::motionPeakHoldMs)
            level.peakDb = std::max(level.db, level.peakDb - fallDb);
    }
}
} // namespace app
