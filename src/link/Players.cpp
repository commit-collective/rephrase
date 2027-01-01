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

// The beat in the track of a beat at `barBeat`, from the status's count: its beat when it already counted this one,
// the next when it is a beat behind, 0 when unknown
std::uint32_t inTrack(std::uint32_t counted, int countedBar, int barBeat) noexcept
{
    if (counted == 0 || countedBar == 0)
        return 0;
    return countedBar == barBeat ? counted : countedBar % 4 + 1 == barBeat ? counted + 1 : 0;
}

// The place in the bar of a beat at or before the counted one
int barBeatOf(std::uint32_t beat, std::uint32_t counted, int countedBar) noexcept
{
    return (countedBar - 1 + 4 - static_cast<int>((counted - beat) % 4)) % 4 + 1;
}

// A quarter of its beat: beats closer than this are the same one
double quarterMs(const Player& p) noexcept
{
    return p.tempo > 0 ? 15000.0 / p.tempo : 100.0;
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
        arrival_[static_cast<std::size_t>(number)] = {};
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
    const std::uint64_t wasTrack = p->track();
    p->sd = s.sd;
    p->usb = s.usb;
    p->state = s.state;
    p->hasTrack = s.trackId != 0;
    p->trackId = s.trackId;
    p->trackSource = s.source;
    p->trackSlot = s.slot;
    // Playing by its flag or its state: a player in a loop from its track's first beat can clear the flag (seen on a
    // CDJ-2000NXS2).
    const bool moving = s.state == kPlayingState || s.state == kLooping;
    p->playing = (s.flags & kPlaying) != 0 || moving;
    auto& arrived = arrival_[static_cast<std::size_t>(s.number)];
    if (p->track() != wasTrack || (p->playing && ! wasPlaying))
    {
        // Its first beat came just before it: there, as it came, and counted in the new status
        if (arrived.beat && nowMs - arrived.ms < quarterMs(*p))
        {
            p->beatMs = p->barBeatMs = arrived.ms;
            p->beatTrack = inTrack(s.beat, s.barBeat, p->beatBar);
        }
        else
            restart_[static_cast<std::size_t>(s.number)] = true;
    }
    arrived.beat = false;
    p->onAir = (s.flags & kOnAir) != 0;
    p->master = (s.flags & kMaster) != 0;
    p->sync = (s.flags & kSync) != 0;
    p->tempo = s.tempo();
    p->pitch = pitchPercent(s.pitch);
    p->beat = s.beat;
    auto& counted = counted_[static_cast<std::size_t>(s.number)];
    counted = {s.beat, s.barBeat, s.beat == counted.beat ? counted.sinceMs : nowMs};
    if (s.barBeat != 0 && s.barBeat != p->barBeat)
    {
        p->barBeat = s.barBeat;
        p->barBeatMs = nowMs;
    }

    auto& loop = loops_[static_cast<std::size_t>(s.number)];
    // Looping on one beat for longer than it lasts: the loop was cut to a beat or less, and the one known is gone
    const bool stays = s.state == kLooping && nowMs - counted.sinceMs > 6 * quarterMs(*p);
    if (s.beat != 0 && p->hasTrack && moving && ! stays)
        loop.beat(s.beat, s.state == kLooping);
    else
        loop.forget();
    p->looping = s.state == kLooping || s.loop || loop.length() != 0;
    if (s.loop)
    {
        p->loopBeats = static_cast<std::uint32_t>(s.loopBeats);
        p->loopFirst = loop.length() == p->loopBeats ? loop.first() : 0; // found, as it only says how long it is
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
    // The same beat again within a quarter beat: a repeat, which keeps the time of the first. Not after a restart.
    // Stopped, it may be the start on the beat it stopped at: kept for the status that says so.
    auto& restart = restart_[static_cast<std::size_t>(b.number)];
    auto& arrived = arrival_[static_cast<std::size_t>(b.number)];
    if (! restart && b.barBeat == p->beatBar && p->beatMs > 0 && nowMs - p->beatMs < quarterMs(*p))
    {
        if (! p->playing)
            arrived = {true, nowMs};
        return;
    }
    arrived = {true, nowMs};
    const double interval = p->tempo > 0 ? 60000.0 / p->tempo : 0;
    const double late = nowMs - (p->beatMs + interval);
    const bool next = interval > 0 && p->beatMs > 0 && p->beatBar != 0 && b.barBeat == p->beatBar % 4 + 1 &&
                      std::fabs(late) < kBeatJumpMs && ! restart;
    restart = false;
    const double at = next && late > 0 ? nowMs - late * (1 - kLaterBeat) : nowMs;
    p->barBeat = b.barBeat;
    p->barBeatMs = at;
    p->beatMs = at;
    p->beatBar = b.barBeat;
    // The beat in the track, from the status's count. Past the end of a loop of known place, its first beat. The count
    // itself can be on the beat at the end, when the loop ends just after it.
    const auto& c = counted_[static_cast<std::size_t>(b.number)];
    std::uint32_t track = inTrack(c.beat, c.barBeat, b.barBeat);
    const std::uint32_t end = p->loopFirst + p->loopBeats;
    if (track != 0 && p->loopBeats != 0 && p->loopFirst != 0 && track >= end &&
        (c.beat < end || (c.beat == end && p->state == kLooping)))
        track = p->loopFirst + (track - p->loopFirst) % p->loopBeats;
    // Back to the first beat of a loop that is not whole bars, the bar's count goes back too
    const bool wraps = p->loopBeats != 0 && p->loopFirst != 0 && (c.beat + 1 == end || c.beat == end);
    if (track == 0 && wraps && c.barBeat != 0 && barBeatOf(p->loopFirst, c.beat, c.barBeat) == b.barBeat)
        track = p->loopFirst;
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
