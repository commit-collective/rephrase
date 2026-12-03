#include "app/Home.h"

#include "engine/Engine.h"
#include "gui/theme/Theme.h"
#include "link/Link.h"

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

Home::Home(engine::Engine& engine, prolink::Link* link) : engine_(engine), link_(link)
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
    else if (e.control == hal::Control::Selector && e.kind == K::Turn && link_ != nullptr)
        pick(e.value);
}

// AUTO, then the players on the link by number. A picked player that left stays in the list until another is picked.
void Home::pick(int steps)
{
    std::array<int, 8> choices {};
    int count = 0, at = 0;
    choices[static_cast<std::size_t>(count++)] = 0;
    bool listed = picked_ == 0;
    for (int i = 0; i < view_.link.playerCount; ++i)
    {
        const int n = view_.link.players[static_cast<std::size_t>(i)].number;
        if (! listed && picked_ < n)
        {
            choices[static_cast<std::size_t>(count++)] = picked_;
            listed = true;
        }
        listed = listed || n == picked_;
        choices[static_cast<std::size_t>(count++)] = n;
    }
    if (! listed)
        choices[static_cast<std::size_t>(count++)] = picked_;
    while (choices[static_cast<std::size_t>(at)] != picked_)
        ++at;
    picked_ = choices[static_cast<std::size_t>(std::clamp(at + steps, 0, count - 1))];
    readLink();
}

void Home::readLink()
{
    using Phase = gui::home::LinkView::Phase;
    auto& v = view_.link;
    if (link_ == nullptr)
    {
        v = {};
        return;
    }
    const auto& s = link_->read();
    using LP = prolink::LinkState::Phase;
    switch (s.state.phase)
    {
    case LP::Off: v.phase = Phase::Off; break;
    case LP::NoNetwork: v.phase = Phase::NoNetwork; break;
    case LP::Listening: v.phase = Phase::Listening; break;
    case LP::On: v.phase = Phase::On; break;
    case LP::NoNumber: v.phase = Phase::NoNumber; break;
    }
    v.number = s.state.number;
    v.address = s.state.address;
    v.devices = s.link.devices;

    v.playerCount = 0;
    int master = 0;
    for (int n = 1; n <= prolink::kMaxPlayer; ++n)
    {
        const auto& p = s.link.players[static_cast<std::size_t>(n)];
        if (! p.present)
            continue;
        v.players[static_cast<std::size_t>(v.playerCount++)] = {n, p.master, p.onAir, p.playing};
        if (p.master && master == 0)
            master = n;
    }
    v.autoPick = picked_ == 0;
    v.followed = v.autoPick ? master : picked_;

    const auto& p = s.link.players[static_cast<std::size_t>(v.followed)]; // [0] is never present
    v.present = p.present;
    v.model = p.name;
    v.hasStatus = p.hasStatus;
    v.hasTrack = p.hasTrack;
    v.playing = p.playing;
    v.onAir = p.onAir;
    v.master = p.master;
    v.sync = p.sync;
    v.looping = p.looping;
    v.tempo = p.tempo;
    v.pitch = p.pitch;
    v.beat = p.beat;
    v.barBeat = p.barBeat;
    v.loopBeats = p.loopBeats;
    v.loopFirst = p.loopFirst;
}

void Home::frame(double nowMs)
{
    readLink();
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
