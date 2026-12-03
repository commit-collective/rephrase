#include "link/Players.h"

namespace prolink
{
namespace
{
bool known(int number) noexcept { return number >= 1 && number <= kMaxPlayer; }
} // namespace

Player* Players::heard(int number, Address from, double nowMs) noexcept
{
    if (! known(number))
        return nullptr;
    auto& p = snapshot_.players[static_cast<std::size_t>(number)];
    if (! p.present)
    {
        p = {};
        loops_[static_cast<std::size_t>(number)].forget();
    }
    p.present = true;
    p.address = from;
    p.heardMs = nowMs;
    return &p;
}

void Players::keepalive(const Keepalive& k, Address from, double nowMs) noexcept
{
    if (k.number < 1 || k.number >= static_cast<int>(devices_.size()))
        return;
    devices_[static_cast<std::size_t>(k.number)] = {from, nowMs};
    if (k.mixer)
        return;
    if (auto* p = heard(k.number, from, nowMs))
        p->name = k.name;
}

void Players::status(const Status& s, Address from, double nowMs) noexcept
{
    auto* p = heard(s.number, from, nowMs);
    if (p == nullptr)
        return;
    if (p->name[0] == 0)
        p->name = s.name;
    p->hasStatus = true;
    p->state = s.state;
    p->hasTrack = s.trackId != 0;
    p->playing = (s.flags & kPlaying) != 0;
    p->onAir = (s.flags & kOnAir) != 0;
    p->master = (s.flags & kMaster) != 0;
    p->sync = (s.flags & kSync) != 0;
    p->tempo = s.tempo();
    p->pitch = pitchPercent(s.pitch);
    p->beat = s.beat;
    if (s.barBeat != 0 && s.barBeat != p->barBeat)
    {
        p->barBeat = s.barBeat;
        p->barBeatMs = nowMs;
    }

    auto& loop = loops_[static_cast<std::size_t>(s.number)];
    const bool moving = s.state == kPlayingState || s.state == kLooping;
    if (s.beat != 0 && p->hasTrack && moving)
        loop.beat(s.beat);
    else
        loop.forget();
    p->looping = s.state == kLooping || s.loop || loop.length() != 0;
    if (s.loop)
    {
        p->loopBeats = static_cast<std::uint32_t>(s.loopBeats);
        p->loopFirst = 0;
    }
    else
    {
        p->loopBeats = loop.length();
        p->loopFirst = loop.first();
    }
}

void Players::beat(const Beat& b, Address from, double nowMs) noexcept
{
    auto* p = heard(b.number, from, nowMs);
    if (p == nullptr)
        return;
    p->barBeat = b.barBeat;
    p->barBeatMs = nowMs;
    if (! p->hasStatus && b.bpm100 > 0) // the tempo from its beats until its status comes
        p->tempo = b.bpm100 / 100.0 * b.pitch / kPitchNormal;
}

void Players::expire(double nowMs) noexcept
{
    for (std::size_t n = 1; n < snapshot_.players.size(); ++n)
    {
        auto& p = snapshot_.players[n];
        if (p.present && nowMs - p.heardMs > kGoneMs)
        {
            p = {};
            loops_[n].forget();
        }
    }
    int devices = 0;
    for (std::size_t n = 1; n < devices_.size(); ++n)
    {
        auto& d = devices_[n];
        if (d.heardMs >= 0 && nowMs - d.heardMs > kGoneMs)
            d = {};
        if (d.heardMs >= 0 && ! (known(static_cast<int>(n)) && snapshot_.players[n].present))
            ++devices;
    }
    snapshot_.devices = devices;
}

bool Players::numberInUse(int number, Address self, double nowMs) const noexcept
{
    if (number < 1 || number >= static_cast<int>(devices_.size()))
        return false;
    const auto& d = devices_[static_cast<std::size_t>(number)];
    return d.heardMs >= 0 && nowMs - d.heardMs <= kGoneMs && d.address != self;
}

int Players::count() const noexcept
{
    int n = 0;
    for (const auto& p : snapshot_.players)
        n += p.present ? 1 : 0;
    return n;
}
} // namespace prolink
