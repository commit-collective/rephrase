#include "app/PastBars.h"

#include "base/WaveColumn.h"
#include "engine/BeatGrid.h"

#include <algorithm>
#include <cmath>

namespace app
{
void PastBars::clear() noexcept
{
    running_ = false;
    brokenMs_ = 0;
    letGo();
}

void PastBars::follow(const Input& in)
{
    const auto& c = in.clock;
    if (in.source != in_.source || in.deck != in_.deck || in.track != in_.track)
        clear();
    if (! c.valid || c.bpm <= 0 || c.barBeat < 1)
    {
        clear();
        in_ = in;
        return;
    }
    if (running_ && c.beatMs != in_.clock.beatMs)
        beat(in);
    if (running_ && (in.loopBeats != in_.loopBeats || in.loopFirst != in_.loopFirst))
        looped(in);
    const bool starts = ! running_;
    in_ = in;
    if (starts)
    {
        running_ = true;
        beat_ = c.barBeat - 1;
        bar_ = 0;
        sinceMs_ = c.beatMs;
        place(0, c.beatMs - static_cast<double>(beat_) * msPerBeat());
    }
    position_ = static_cast<double>(beat_) + std::max(0.0, in.nowMs - c.beatMs) / msPerBeat();
    const auto now = static_cast<std::int64_t>(position_ / 4);
    while (bar_ < now)
    {
        ++bar_;
        place(bar_, c.beatMs + static_cast<double>(4 * bar_ - beat_) * msPerBeat());
    }
    if (chosen() && in.lengthBeats != beats_)
        choose();
    if (chosen() && chosen_ < 4 * (bar_ - kShown))
        letGo();
}

// A beat packet: the beats since the last one, and whether they are the ones that were due.
void PastBars::beat(const Input& in)
{
    const auto k = std::llround((in.clock.beatMs - in_.clock.beatMs) / msPerBeat());
    if (k < 0 || (beat_ + k) % 4 != in.clock.barBeat - 1)
    {
        clear();
        return;
    }
    beat_ += k;
    jumped(in, k);
    if (in.clock.barBeat != 1)
        return;
    // It says when the bar really started
    const auto bar = beat_ / 4;
    const auto last = in_;
    in_ = in;
    while (bar_ < bar)
    {
        ++bar_;
        place(bar_, in.clock.beatMs - static_cast<double>(4 * (bar - bar_)) * msPerBeat());
    }
    place(bar, in.clock.beatMs);
    in_ = last;
}

void PastBars::jumped(const Input& in, std::int64_t k)
{
    if (in.trackBeat == 0 || in_.trackBeat == 0)
        return;
    engine::Grid due;
    due.anchor = {.frame = 0, .barBeat = in_.clock.barBeat, .trackBeat = in_.trackBeat};
    due.loopBeats = in_.loopBeats;
    due.loopFirst = in_.loopFirst;
    if (due.beatAt(k).trackBeat != in.trackBeat)
        brokenMs_ = in.clock.beatMs;
}

// Into a loop or out of one: the beats of its last round are known, not those before.
void PastBars::looped(const Input& in) noexcept
{
    const auto first = in.loopFirst != 0 ? in.loopFirst : in_.loopFirst;
    const auto beats = in.loopFirst != 0 ? in.loopBeats : in_.loopBeats;
    const bool inside = first != 0 && in.trackBeat >= first && in.trackBeat - first <= beats;
    const double known =
        in.clock.beatMs - (inside ? static_cast<double>(in.trackBeat - first) * 60000.0 / in.clock.bpm : 0.0);
    brokenMs_ = std::max(brokenMs_, known);
}

// Bar `bar` starts at `startMs`, in the waveform and in the track too.
void PastBars::place(std::int64_t bar, double startMs)
{
    const double ago = in_.nowMs - startMs;
    auto& b = bars_[static_cast<std::size_t>(bar % kHeld)];
    b.startMs = startMs;
    b.column = static_cast<double>(in_.columns) - ago / WaveHistory::kColumnMs;
    b.positionMs = in_.positionMs < 0 ? -1 : in_.positionMs - ago * in_.rate;
    b.rate = in_.rate;
}

bool PastBars::touch(int bar)
{
    const auto touched = bar_ - (kShown - 1) + bar;
    if (! running_ || bar < 0 || bar >= kShown || touched < 0 || at(touched).startMs < sinceMs_)
        return false;
    if (chosen() && 4 * touched < chosen_ + beats_ && 4 * touched + 4 > chosen_)
    {
        letGo();
        return true;
    }
    touched_ = touched;
    latest_ = 4 * bar_;
    choose();
    return chosen();
}

void PastBars::choose() noexcept
{
    beats_ = in_.lengthBeats;
    chosen_ = std::min(4 * touched_, latest_ - beats_);
    if (chosen_ < 0 || chosen_ < 4 * (bar_ - kShown) || at(chosen_ / 4).startMs < sinceMs_)
        letGo();
}

std::optional<PastBars::End> PastBars::end() const noexcept
{
    if (! chosen())
        return std::nullopt;
    const auto beat = chosen_ + beats_, bar = beat / 4;
    const auto into = static_cast<double>(beat % 4);
    const double perBeat = bar < bar_ ? (at(bar + 1).startMs - at(bar).startMs) / 4 : msPerBeat();
    return End{.ms = at(bar).startMs + into * perBeat, .barBeat = static_cast<int>(beat % 4) + 1};
}

void PastBars::fill(gui::home::CaptureView& v, const WaveHistory* heard, const prolink::TrackWave* track) const
{
    using View = gui::home::CaptureView;
    v.beats = running_;
    for (int i = 0; i < kShown; ++i)
    {
        auto& out = v.bars[static_cast<std::size_t>(i)];
        out = {};
        const auto bar = bar_ - (kShown - 1) + i;
        if (! running_ || bar < 0)
            continue;
        const auto& b = at(bar);
        const bool plays = bar == bar_;
        out.known = b.startMs >= sinceMs_;
        const double lengthMs = plays ? 4 * msPerBeat() : at(bar + 1).startMs - b.startMs;
        out.share =
            plays ? static_cast<float>(std::clamp((position_ - 4 * static_cast<double>(bar)) / 4, 0.0, 1.0)) : 1.0f;
        const bool reads = track != nullptr && track->perSecond > 0 && b.positionMs >= 0;
        if (! reads && heard == nullptr)
            continue;
        const double perMs = reads ? b.rate * track->perSecond / 1000 : 1 / WaveHistory::kColumnMs;
        const double from = reads ? b.positionMs * track->perSecond / 1000 : b.column;
        const double perPx = lengthMs * perMs / View::kWavePx;
        const auto px = static_cast<int>(std::lround(out.share * static_cast<float>(View::kWavePx)));
        const auto loudest = [&](std::int64_t a, std::int64_t z)
        {
            return reads ? base::loudest<base::WaveLevel>(track->columns, a, z)
                         : base::WaveLevel{heard->loudest(a, z).level};
        };
        // What was heard before the first beat is not on its grid
        const int first =
            out.known ? 0 : static_cast<int>(std::lround((sinceMs_ - b.startMs) / lengthMs * View::kWavePx));
        for (int x = std::max(first, 0); x < px; ++x)
            out.wave[static_cast<std::size_t>(x)] =
                base::smoothColumn(from + x * perPx, from + (x + 1) * perPx, loudest);
    }
    v.mark = chosen() ? View::Mark::Chosen : View::Mark::None;
    v.from = static_cast<float>(chosen_ - 4 * (bar_ - (kShown - 1)));
    v.to = v.from + static_cast<float>(beats_);
}
} // namespace app
