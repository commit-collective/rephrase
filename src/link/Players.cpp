#include "link/Players.h"

#include <cmath>

namespace prolink
{
namespace
{
bool known(int number) noexcept
{
    return number >= 1 && number <= kMaxPlayer;
}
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
        counted_[static_cast<std::size_t>(number)] = {};
        restart_[static_cast<std::size_t>(number)] = false;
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
    const bool wasPlaying = p->playing;
    const std::uint32_t wasTrack = p->trackId;
    p->state = s.state;
    p->hasTrack = s.trackId != 0;
    p->trackId = s.trackId;
    p->trackSource = s.source;
    p->trackSlot = s.slot;
    // Playing by its flag or its state: a player in a loop from its track's first beat can clear the flag (seen on a
    // CDJ-2000NXS2).
    const bool moving = s.state == kPlayingState || s.state == kLooping;
    p->playing = (s.flags & kPlaying) != 0 || moving;
    if (s.trackId != wasTrack || (p->playing && ! wasPlaying))
        restart_[static_cast<std::size_t>(s.number)] = true;
    p->onAir = (s.flags & kOnAir) != 0;
    p->master = (s.flags & kMaster) != 0;
    p->sync = (s.flags & kSync) != 0;
    p->tempo = s.tempo();
    p->pitch = pitchPercent(s.pitch);
    p->beat = s.beat;
    counted_[static_cast<std::size_t>(s.number)] = {s.beat, s.barBeat};
    if (s.barBeat != 0 && s.barBeat != p->barBeat)
    {
        p->barBeat = s.barBeat;
        p->barBeatMs = nowMs;
    }

    auto& loop = loops_[static_cast<std::size_t>(s.number)];
    if (s.beat != 0 && p->hasTrack && moving)
        loop.beat(s.beat, s.state == kLooping);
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
    // The same beat again within a quarter beat: a repeat, which keeps the time of the first
    const double quarterMs = p->tempo > 0 ? 15000.0 / p->tempo : 100.0;
    if (b.barBeat == p->beatBar && p->beatMs > 0 && nowMs - p->beatMs < quarterMs)
        return;
    const double interval = p->tempo > 0 ? 60000.0 / p->tempo : 0;
    const double late = nowMs - (p->beatMs + interval);
    auto& restart = restart_[static_cast<std::size_t>(b.number)];
    const bool next = interval > 0 && p->beatMs > 0 && p->beatBar != 0 && b.barBeat == p->beatBar % 4 + 1 &&
                      std::fabs(late) < kBeatJumpMs && ! restart;
    restart = false;
    const double at = next && late > 0 ? nowMs - late * (1 - kLaterBeat) : nowMs;
    p->barBeat = b.barBeat;
    p->barBeatMs = at;
    p->beatMs = at;
    p->beatBar = b.barBeat;
    // The beat in the track: the status's when it already counted this beat, the next one when it is a beat behind.
    // Past the end of a loop of known place, its first beat.
    const auto& c = counted_[static_cast<std::size_t>(b.number)];
    std::uint32_t track = 0;
    if (c.beat != 0 && c.barBeat != 0)
        track = c.barBeat == b.barBeat ? c.beat : c.barBeat % 4 + 1 == b.barBeat ? c.beat + 1 : 0;
    if (track != 0 && p->loopBeats != 0 && p->loopFirst != 0 && c.beat < p->loopFirst + p->loopBeats &&
        track >= p->loopFirst + p->loopBeats)
        track = p->loopFirst + (track - p->loopFirst) % p->loopBeats;
    p->beatTrack = track;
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
            counted_[n] = {};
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
