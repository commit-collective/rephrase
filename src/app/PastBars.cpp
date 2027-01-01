#include "app/PastBars.h"

#include "engine/BeatGrid.h"

#include <algorithm>
#include <cmath>

namespace app
{
namespace
{
constexpr double kSteady = 2e-4;                                    // of a tempo: less is the same one, reported again
constexpr int kWindowBeats = 4 * gui::home::CaptureView::kPastBars; // a window stays on the page
} // namespace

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
    if ((in.windowGrid > 0) != windowed())
        letGo();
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
        first_ = beat_;
        place(0, c.beatMs - static_cast<double>(beat_) * msPerBeat());
        heard(beat_) = {c.beatMs, c.bpm, in.trackBeat};
    }
    position_ = static_cast<double>(beat_) + std::max(0.0, in.nowMs - c.beatMs) / msPerBeat();
    const auto now = static_cast<std::int64_t>(position_ / 4);
    while (bar_ < now)
    {
        ++bar_;
        place(bar_, c.beatMs + static_cast<double>(4 * bar_ - beat_) * msPerBeat());
    }
    if (windowed())
        return followWindow();
    if (chosen() && in.lengthBeats != length_)
        choose();
    if (chosen() && chosen_ < 4 * oldest(length_))
        letGo();
}

void PastBars::followWindow() noexcept
{
    length_ = in_.lengthBeats;
    if (pinned_)
        pinAt(chosen_); // another LENGTH may not fit from there, and its audio goes
    if (! pinned_)
        release();
}

void PastBars::release() noexcept
{
    pinned_ = false;
    if (! windowed() || ! running_)
        return;
    const auto first = boundary() - length_;
    chosen_ = first >= oldestBeat() ? first : -1;
}

void PastBars::pinAt(std::int64_t first) noexcept
{
    pinned_ = first >= oldestBeat() && first < boundary() - length_;
    chosen_ = pinned_ ? first : -1;
    if (! pinned_)
        release();
}

void PastBars::move(int beats) noexcept
{
    if (! windowed() || ! chosen() || beats == 0)
        return;
    const std::int64_t grid = std::clamp(in_.windowGrid, 1, 4);
    const auto oldest = (oldestBeat() + grid - 1) / grid * grid;
    // At its oldest already, a turn further back leaves it there
    pinAt(beats < 0 ? std::max(chosen_ + beats, std::min(oldest, chosen_)) : chosen_ + beats);
}

void PastBars::pick(double beats) noexcept
{
    if (! windowed() || ! chosen())
        return;
    const int unit = std::clamp(length_, 1, 4);
    const auto first = static_cast<std::int64_t>(std::floor((position_ + beats) / unit)) * unit;
    const auto oldest = (oldestBeat() + unit - 1) / unit * unit;
    pinAt(std::max(first, oldest));
}

int PastBars::beatsBack() const noexcept
{
    return pinned_ ? static_cast<int>(boundary() - chosen_) - length_ : 0;
}

double PastBars::playing() const noexcept
{
    return static_cast<double>(chosen_) + std::fmod(position_ - static_cast<double>(chosen_), std::max(length_, 1)) -
           position_;
}

double PastBars::turnMs() const noexcept
{
    const auto turns = static_cast<std::int64_t>(position_ - static_cast<double>(chosen_)) / std::max(length_, 1);
    return msOf(chosen_ + turns * length_);
}

std::int64_t PastBars::boundary() const noexcept
{
    if (in_.sinceLoop >= 0)
        return std::llround(position_ - in_.sinceLoop);
    const int grid = std::clamp(in_.windowGrid, 1, 4);
    return static_cast<std::int64_t>(position_) / grid * grid;
}

std::int64_t PastBars::oldestBeat() const noexcept
{
    auto beat = std::max({first_, beat_ - kHeardBeats + 1,
                          static_cast<std::int64_t>(std::ceil(position_ - static_cast<double>(kWindowBeats)))});
    while (beat <= beat_ && heard(beat).ms < in_.heldMs)
        ++beat;
    return beat;
}

double PastBars::msOf(std::int64_t beat) const noexcept
{
    return beat <= beat_ ? heard(beat).ms : in_.clock.beatMs + static_cast<double>(beat - beat_) * msPerBeat();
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
    hear(in, k);
    beat_ += k;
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

// The k beats up to this packet's. Those whose packets were lost are where the deck went, if it went on as it was.
void PastBars::hear(const Input& in, std::int64_t k) noexcept
{
    engine::Grid due;
    due.anchor = {.frame = 0, .barBeat = in_.clock.barBeat, .trackBeat = in_.trackBeat};
    due.loopBeats = in_.loopBeats;
    due.loopFirst = in_.loopFirst;
    const bool knows = in.trackBeat != 0 && in_.trackBeat != 0;
    const bool jumped = knows && due.beatAt(k).trackBeat != in.trackBeat;
    if (jumped)
        brokenMs_ = in.clock.beatMs;
    for (auto i = std::max<std::int64_t>(1, k - kHeardBeats + 1); i < k; ++i)
    {
        const double share = static_cast<double>(i) / static_cast<double>(k);
        heard(beat_ + i) = {std::lerp(in_.clock.beatMs, in.clock.beatMs, share), in.clock.bpm,
                            knows && ! jumped ? due.beatAt(i).trackBeat : 0};
    }
    heard(beat_ + k) = {in.clock.beatMs, in.clock.bpm, in.trackBeat};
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

void PastBars::place(std::int64_t bar, double startMs)
{
    bars_[static_cast<std::size_t>(bar % kHeld)].startMs = startMs;
}

bool PastBars::touch(double beats)
{
    const auto touched = static_cast<std::int64_t>(std::floor((position_ + beats) / 4));
    if (! running_ || touched > bar_ || touched < std::max<std::int64_t>(bar_ - kShown, 0) ||
        at(touched).startMs < sinceMs_)
        return false;
    if (chosen() && 4 * touched < chosen_ + length_ && 4 * touched + 4 > chosen_)
    {
        letGo();
        return true;
    }
    return choose(touched);
}

bool PastBars::last()
{
    return running_ && choose(bar_);
}

bool PastBars::choose(std::int64_t bar) noexcept
{
    touched_ = bar;
    latest_ = 4 * bar_;
    choose();
    return chosen();
}

void PastBars::choose() noexcept
{
    length_ = in_.lengthBeats;
    chosen_ = std::min(4 * touched_, latest_ - length_);
    if (chosen_ < 0 || chosen_ < 4 * oldest(length_) || at(chosen_ / 4).startMs < sinceMs_)
        letGo();
}

std::optional<PastBars::Span> PastBars::span() const noexcept
{
    if (! chosen() || length_ > engine::kLongestTake)
        return std::nullopt;
    const auto end = chosen_ + length_;
    Span s;
    s.beats = length_;
    s.barBeat = static_cast<int>(chosen_ % 4) + 1;
    s.endMs = msOf(end);
    s.lastMs = in_.clock.beatMs;
    s.after = static_cast<int>(beat_ - end);
    const double bpm = end <= beat_ ? heard(end).bpm : in_.clock.bpm;
    bool steady = true;
    for (int i = 0; i < length_; ++i)
    {
        const auto& b = heard(chosen_ + i);
        s.track[static_cast<std::size_t>(i)] = chosen_ + i <= beat_ ? b.track : 0;
        steady = steady && std::fabs(b.bpm - bpm) <= kSteady * bpm;
    }
    // At one tempo it tells their length better than two packets do
    s.startMs = steady ? s.endMs - length_ * 60000.0 / bpm : msOf(chosen_);
    return s;
}

void PastBars::fill(gui::home::CaptureView& v) const
{
    using View = gui::home::CaptureView;
    v.beats = running_;
    v.kept = v.other = {};
    if (! chosen())
        return;
    const auto from = static_cast<float>(static_cast<double>(chosen_) - position_);
    v.kept = {windowed() ? View::Mark::Window : View::Mark::Chosen, from, from + static_cast<float>(length_)};
}
} // namespace app
