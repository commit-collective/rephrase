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

double Scheduler::nextBar(double frame, std::int64_t packetNs) const noexcept
{
    if (! clock_.valid)
        return frame;
    Grid m = clock_;
    m.loopBeats = m.loopFirst = 0; // the bars, whatever the master loops
    // An anchor already there when asked is a beat gone by: the same packet sent again, its frame estimated a little
    // later, is not a bar to come.
    // A repeat can come in a later receive, with a later time: anything within a quarter beat of it is the same.
    const bool gone = packetNs != 0 && m.framesPerBeat > 0 &&
                      std::fabs(static_cast<double>(m.packetNs - packetNs)) * 1e-9 * rate_ < m.framesPerBeat * 0.25;
    const auto b = nextStart(m, gone ? std::max(frame, m.anchor.frame + m.framesPerBeat * 0.5) : frame, 4);
    return b ? b->frame : frame;
}

std::int64_t Scheduler::due(Request& r, std::uint64_t base) const noexcept
{
    if (! r.pending)
        return 0;
    double at = nextBar(r.from, r.packet);
    if (clock_.valid && at < static_cast<double>(base))
    {
        r.from = static_cast<double>(base);
        r.packet = 0;
        at = nextBar(r.from, r.packet);
    }
    return std::llround(at);
}

double Scheduler::beatsToLaunch(int slot, double at) const noexcept
{
    const auto& r = launch_[index(slot)];
    if (clock_.framesPerBeat <= 0)
        return -1;
    return std::max(0.0, (nextBar(r.from, r.packet) - at) / clock_.framesPerBeat);
}
} // namespace engine
