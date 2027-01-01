#include "app/DirectWindow.h"

#include "app/DirectCut.h"

#include <algorithm>
#include <cmath>

namespace app
{
namespace
{
double beatLength(const prolink::GridBeat& b) noexcept
{
    return 60000.0 * 100 / b.bpm100;
}
} // namespace

double beatAt(std::span<const prolink::GridBeat> grid, double ms) noexcept
{
    const auto after = std::upper_bound(grid.begin(), grid.end(), ms,
                                        [](double at, const prolink::GridBeat& b) { return at < b.timeMs; });
    if (after == grid.begin())
        return 1 + (ms - grid.front().timeMs) / beatLength(grid.front());
    const auto& b = *(after - 1);
    const auto beat = static_cast<double>(after - grid.begin());
    const double length = after == grid.end() ? beatLength(b) : static_cast<double>(after->timeMs) - b.timeMs;
    return beat + (ms - b.timeMs) / length;
}

double msAt(std::span<const prolink::GridBeat> grid, double beat) noexcept
{
    if (beat < 1)
        return grid.front().timeMs - (1 - beat) * beatLength(grid.front());
    const auto whole = static_cast<std::uint32_t>(beat);
    const double from = beatMs(grid, whole);
    return from + (beat - whole) * (beatMs(grid, whole + 1) - from);
}

double barPhase(std::span<const prolink::GridBeat> grid, double beat) noexcept
{
    const double whole = std::floor(beat);
    const auto known = std::clamp(whole, 1.0, static_cast<double>(grid.size()));
    const int place = grid[static_cast<std::size_t>(known) - 1].barBeat - 1;
    const double phase = std::fmod(place + (whole - known), 4.0);
    return (phase < 0 ? phase + 4 : phase) + (beat - whole);
}

double LoopSpan::at(double ms) const noexcept
{
    const double length = toMs - fromMs;
    return ms - length * std::floor((ms - fromMs) / length);
}

std::optional<LoopSpan> loopSpan(std::span<const prolink::GridBeat> grid, std::uint32_t loopFirst,
                                 std::uint32_t loopBeats, std::uint32_t trackBeat, double longestMs) noexcept
{
    if (grid.empty() || loopFirst == 0 || loopBeats == 0 || trackBeat < loopFirst || trackBeat >= loopFirst + loopBeats)
        return std::nullopt;
    const LoopSpan span{msAt(grid, loopFirst), msAt(grid, static_cast<double>(loopFirst) + loopBeats)};
    const double length = span.toMs - span.fromMs;
    if (! (length > 0) || length > longestMs)
        return std::nullopt;
    return span;
}

int DirectWindow::blockOf(double beat, int from) const noexcept
{
    return from + static_cast<int>(std::floor((beat - from) / beats_)) * beats_;
}

int DirectWindow::held(int first) const noexcept
{
    return std::clamp(first, 1, std::max(last_ - beats_ + 1, 1));
}

void DirectWindow::follow(const Input& in)
{
    on_ = false;
    if (in.grid.empty() || in.length < 1 ||
        std::ranges::any_of(in.grid, [](const prolink::GridBeat& b) { return b.bpm100 == 0; }))
        return;
    if (in.track != track_)
    {
        track_ = in.track;
        pinned_ = false;
        const auto bar =
            std::find_if(in.grid.begin(), in.grid.end(), [](const prolink::GridBeat& b) { return b.barBeat == 1; });
        origin_ = barOne_ = bar == in.grid.end() ? 1 : static_cast<int>(bar - in.grid.begin()) + 1;
        if (in.still)
            first_ = origin_;
    }
    last_ = static_cast<int>(in.grid.size());
    pinned_ = pinned_ || in.still;
    if (! in.still)
        now_ = in.now;
    beats_ = in.length;
    if (pinned_)
        first_ = held(first_);
    else if (in.loop > 0)
    {
        first_ = in.loopFirst;
        beats_ = in.loop;
    }
    else
        first_ = held(blockOf(now_, origin_));
    const double ms = msAt(in.grid, first_ + beats_) - msAt(in.grid, first_);
    on_ = ms >= kShortestMs * beats_ && ms <= in.longestMs;
}

void DirectWindow::move(int beats) noexcept
{
    first_ = held(first_ + beats);
    origin_ = first_;
    pinned_ = true;
}

void DirectWindow::jump(int steps, int beats) noexcept
{
    while (steps != 0 && held(first_ + steps * beats) != first_ + steps * beats)
        steps += steps > 0 ? -1 : 1;
    if (steps != 0)
        move(steps * beats);
}

void DirectWindow::pick(double beat) noexcept
{
    const int to = held(blockOf(beat, first_));
    origin_ = first_;
    first_ = to;
    pinned_ = now_ < to || now_ >= to + beats_;
}

WindowRound::Place WindowRound::at(std::span<const prolink::GridBeat> grid, int first, int beats, const Clock& clock,
                                   double nowMs) noexcept
{
    const auto wrap = [](double x, double by) { return x - by * std::floor(x / by); };
    if (lastMs_ < 0)
        into_ = 0;
    const double here = first + std::floor(wrap(into_, beats));
    const double own = 60000 / (msAt(grid, here + 1) - msAt(grid, here));
    double times = 1; // the clock's tempo is taken twice or half, whichever is the closest to the track's
    if (clock.valid && clock.halfDouble)
        for (const double t : {0.5, 2.0})
            if (std::fabs(std::log(clock.bpm * t / own)) < std::fabs(std::log(clock.bpm * times / own)))
                times = t;
    const double bpm = clock.valid ? clock.bpm * times : own;
    if (lastMs_ >= 0)
        into_ += (nowMs - lastMs_) * bpm / 60000;
    lastMs_ = nowMs;
    if (clock.valid)
    {
        // Bar on bar, as far as the window's length and the clock's bar allow it
        const double period = std::min(beats % 4 == 0 ? 4.0 : beats < 4 ? beats : 1.0, 4 * times);
        const double off = clock.beat * times - barPhase(grid, first + into_);
        into_ += off - period * std::round(off / period);
    }
    into_ = wrap(into_, beats);
    return {first + into_, bpm / own};
}
} // namespace app
