#include "engine/Scheduler.h"

#include <algorithm>
#include <cmath>

namespace engine
{
void Scheduler::setClock(const Grid& g) noexcept
{
    clock_ = g;
    tempo_.update(g.valid && g.framesPerBeat > 0, g.framesPerBeat > 0 ? rate_ * 60.0 / g.framesPerBeat : 0);
}

double Scheduler::nextBar(double frame, std::int64_t packetNs, int beats) const noexcept
{
    if (! clock_.valid)
        return frame;
    if (beats == 0)
        beats = launchBeats_;
    Grid m = clock_;
    // An anchor already there when asked is a beat gone by: the same packet sent again, its frame estimated a little
    // later, is not a bar to come.
    // A repeat can come in a later receive, with a later time: anything within a quarter beat of it is the same.
    const bool gone = packetNs != 0 && m.framesPerBeat > 0 &&
                      std::fabs(static_cast<double>(m.packetNs - packetNs)) * 1e-9 * rate_ < m.framesPerBeat * 0.25;
    const double from = gone ? std::max(frame, m.anchor.frame + m.framesPerBeat * 0.5) : frame;
    const std::uint32_t at = m.anchor.trackBeat, first = m.loopFirst, length = m.loopBeats;
    // A master loop shorter than LAUNCH QUANTIZE never reaches a bar that far: its first beat instead
    if (length > 0 && first > 0 && at >= first && at < first + length && length < static_cast<std::uint32_t>(beats))
    {
        const double loop = length * m.framesPerBeat;
        double start = m.anchor.frame + ((first + length - at) % length) * m.framesPerBeat;
        if (start < from)
            start += std::ceil((from - start) / loop - 1e-6) * loop;
        return start;
    }
    m.loopBeats = m.loopFirst = 0; // the bars, whatever the master loops
    const auto b = nextStart(m, from, beats);
    return b ? b->frame : frame;
}

// At once, but not with its boundary this near: it waits, unheard, rather than play the end of a round first. A clock
// just started has its first bar about as near (app/Home.h).
Scheduler::Request Scheduler::asked(double from, int beats) const noexcept
{
    constexpr double kNearSeconds = 0.08;
    const bool now = atOnce_ && beats == 0 && nextBar(from, clock_.packetNs) - from > kNearSeconds * rate_;
    return {true, now, from, clock_.packetNs, beats};
}

double Scheduler::boundary(Request& r, std::uint64_t base) const noexcept
{
    return r.pending && r.atOnce ? nextBar(r.from, r.packet, r.beats) : due(r, base);
}

double Scheduler::beatsFromLoop(std::uint64_t base) noexcept
{
    if (! loop_.pending || clock_.framesPerBeat <= 0)
        return 0;
    return std::max(0.0, (boundary(loop_, base) - due(loop_, base)) / clock_.framesPerBeat);
}

double Scheduler::due(Request& r, std::uint64_t base) const noexcept
{
    if (! r.pending)
        return 0;
    if (r.atOnce)
        return std::max(r.from, static_cast<double>(base));
    // Compared as the frame it falls on, as the period plays it. One that rounds to a frame before the period fell in
    // a period that did not play it: another master's bar, or a request left over without bars. Without bars it falls
    // at once, at the period's first frame, so a take starts from its top.
    double at = nextBar(r.from, r.packet, r.beats);
    if (std::llround(at) < static_cast<std::int64_t>(base))
    {
        r.from = static_cast<double>(base);
        r.packet = 0;
        at = nextBar(r.from, r.packet, r.beats);
    }
    return at;
}

double Scheduler::beatsTo(const Request& r, double at) const noexcept
{
    if (clock_.framesPerBeat <= 0)
        return -1;
    return r.atOnce ? 0 : std::max(0.0, (nextBar(r.from, r.packet, r.beats) - at) / clock_.framesPerBeat);
}
} // namespace engine
