// Host tests of the Pro DJ Link packets, the loop finder and the players' table (scripts/host-tests.sh). The packets
// are built here the way Deckbench's simulated players build theirs.
#include "link/LoopTracker.h"
#include "link/Packets.h"
#include "link/Players.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <vector>

namespace
{
int failures = 0;

#define CHECK(x)                                                                                                       \
    do                                                                                                                 \
    {                                                                                                                  \
        if (! (x))                                                                                                     \
        {                                                                                                              \
            std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #x);                                                   \
            ++failures;                                                                                                \
        }                                                                                                              \
    } while (0)

using Bytes = std::vector<std::uint8_t>;
constexpr std::uint8_t kMagic[] = {0x51, 0x73, 0x70, 0x74, 0x31, 0x57, 0x6D, 0x4A, 0x4F, 0x4C};

Bytes head(std::uint8_t type, const char* name, std::size_t size, std::size_t nameAt)
{
    Bytes p(size);
    std::memcpy(p.data(), kMagic, sizeof kMagic);
    p[0x0a] = type;
    std::memcpy(p.data() + nameAt, name, std::strlen(name));
    return p;
}

void put32(Bytes& p, std::size_t at, std::uint32_t v)
{
    p[at] = static_cast<std::uint8_t>(v >> 24);
    p[at + 1] = static_cast<std::uint8_t>(v >> 16);
    p[at + 2] = static_cast<std::uint8_t>(v >> 8);
    p[at + 3] = static_cast<std::uint8_t>(v);
}

void put16(Bytes& p, std::size_t at, int v)
{
    p[at] = static_cast<std::uint8_t>(v >> 8);
    p[at + 1] = static_cast<std::uint8_t>(v);
}

struct Deck
{
    int number = 2;
    bool playing = true, master = false, sync = false, onAir = true;
    int state = 3;
    std::uint32_t pitch = prolink::kPitchNormal;
    int bpm100 = 12800;
    std::uint32_t beat = 133, rbid = 102;
    int barBeat = 1;
    int slot = 3;
    int usb = 0, sd = 4; // its drives: 0 for one that is in, 4 for none
    std::size_t size = 0x124;
};

Bytes status(const Deck& d)
{
    auto p = head(0x0a, "CDJ-2000NXS2", std::max<std::size_t>(d.size, 0xd4), 0x0b);
    p[0x1f] = 0x01;
    p[0x20] = 0x03;
    p[0x21] = static_cast<std::uint8_t>(d.number);
    p[0x24] = static_cast<std::uint8_t>(d.number);
    p[0x28] = static_cast<std::uint8_t>(d.number);
    p[0x29] = static_cast<std::uint8_t>(d.slot);
    p[0x2a] = 1;
    put32(p, 0x2c, d.rbid);
    p[0x6f] = static_cast<std::uint8_t>(d.usb);
    p[0x73] = static_cast<std::uint8_t>(d.sd);
    p[0x7b] = static_cast<std::uint8_t>(d.state);
    p[0x89] = static_cast<std::uint8_t>(0x84 | (d.playing ? 0x40 : 0) | (d.onAir ? 0x08 : 0) | (d.master ? 0x20 : 0) |
                                        (d.sync ? 0x10 : 0));
    put32(p, 0x8c, d.pitch);
    put16(p, 0x90, 0x8000);
    put16(p, 0x92, d.bpm100);
    put32(p, 0xa0, d.beat);
    p[0xa6] = static_cast<std::uint8_t>(d.barBeat);
    p.resize(d.size); // a shorter one is cut
    return p;
}

Bytes beat(int number, int barBeat, int bpm100)
{
    auto p = head(0x28, "CDJ-2000NXS2", 0x60, 0x0b);
    p[0x21] = static_cast<std::uint8_t>(number);
    p[0x55] = 0x10; // the pitch's three bytes: 0x100000
    put16(p, 0x5a, bpm100);
    p[0x5c] = static_cast<std::uint8_t>(barBeat);
    return p;
}

bool near(double a, double b)
{
    return std::fabs(a - b) < 1e-6;
}

void keepalives()
{
    const prolink::Address at{127, 0, 0, 46};
    const prolink::Mac mac{1, 2, 3, 4, 5, 6};
    const auto bytes = prolink::makeKeepalive("rephrase", 7, at, mac, 3);
    CHECK(bytes.size() == 0x36);
    CHECK(bytes[0x0a] == 0x06 && bytes[0x21] == 0x02 && bytes[0x23] == 0x36 && bytes[0x34] == 0x01);
    const auto k = prolink::parseKeepalive(bytes);
    CHECK(k.has_value());
    CHECK(k->number == 7 && std::strcmp(k->name.data(), "rephrase") == 0);
    CHECK(k->address == at && k->mac == mac && ! k->mixer);
    CHECK(bytes[0x30] == 3);

    auto mixer = Bytes(bytes.begin(), bytes.end());
    mixer[0x24] = 33;
    mixer[0x25] = 2;
    mixer[0x34] = 3;
    CHECK(prolink::parseKeepalive(mixer)->mixer);

    auto bad = Bytes(bytes.begin(), bytes.end());
    bad[0] = 0;
    CHECK(! prolink::parseKeepalive(bad));
    CHECK(! prolink::parseKeepalive(Bytes(bytes.begin(), bytes.begin() + 0x20)));
}

void statuses()
{
    Deck d;
    d.pitch = prolink::kPitchNormal + prolink::kPitchNormal / 50; // +2 %
    const auto s = prolink::parseStatus(status(d));
    CHECK(s.has_value());
    CHECK(s->number == 2 && std::strcmp(s->name.data(), "CDJ-2000NXS2") == 0);
    CHECK(s->trackId == 102 && s->source == 2 && s->slot == 3);
    CHECK(s->state == prolink::kPlayingState);
    CHECK(s->usb && ! s->sd);
    CHECK((s->flags & prolink::kPlaying) && (s->flags & prolink::kOnAir) && ! (s->flags & prolink::kMaster));
    CHECK(std::fabs(s->tempo() - 128.0 * 1.02) < 0.001);
    CHECK(std::fabs(prolink::pitchPercent(s->pitch) - 2.0) < 0.001);
    CHECK(s->beat == 133 && s->barBeat == 1 && ! s->loop);

    d.size = 0xd4; // a CDJ-2000's
    CHECK(prolink::parseStatus(status(d)).has_value());
    d.size = 0xa0;
    CHECK(! prolink::parseStatus(status(d)));

    Deck none; // no track: no tempo (0xffff), and no beat
    none.rbid = 0;
    none.bpm100 = 0xffff;
    none.beat = 0xffffffffu;
    none.barBeat = 0;
    const auto n = prolink::parseStatus(status(none));
    CHECK(n->tempo() == 0 && n->beat == 0 && n->barBeat == 0);

    none.usb = 2; // on its way out
    none.sd = 0;
    const auto out = prolink::parseStatus(status(none));
    CHECK(! out->usb && out->sd);

    Deck cdj3000; // a CDJ-3000 says where its loop is
    cdj3000.size = 0x200;
    auto bytes = status(cdj3000);
    put32(bytes, 0x1b6, 1000);
    put32(bytes, 0x1be, 1029);
    put16(bytes, 0x1c8, 4);
    const auto l = prolink::parseStatus(bytes);
    CHECK(l->loop && l->loopBeats == 4 && near(l->loopStartMs, 65536.0));

    const auto b = prolink::parseBeat(beat(3, 4, 12400));
    CHECK(b && b->number == 3 && b->barBeat == 4 && b->bpm100 == 12400 && b->pitch == prolink::kPitchNormal);
    CHECK(! prolink::parseBeat(beat(3, 0, 12400)));
}

void loops()
{
    prolink::LoopTracker t;
    for (std::uint32_t b = 120; b <= 132; ++b) // plays up to a loop of 4 from 129
        t.beat(b, false);
    CHECK(t.length() == 0);
    for (std::uint32_t b = 129; b <= 132; ++b) // the player says it loops: the first round is enough
        t.beat(b, true);
    t.beat(129, true);
    CHECK(t.length() == 4 && t.first() == 129);
    for (std::uint32_t b = 130; b <= 140; ++b) // leaves it
        t.beat(b, false);
    CHECK(t.length() == 0);

    prolink::LoopTracker quiet; // a player that does not say it loops: two rounds the same
    for (std::uint32_t b = 120; b <= 144; ++b)
        quiet.beat(b, false);
    for (std::uint32_t b = 129; b <= 144; ++b)
        quiet.beat(b, false);
    CHECK(quiet.length() == 0);
    quiet.beat(129, false);
    CHECK(quiet.length() == 16 && quiet.first() == 129);

    prolink::LoopTracker beatJump; // a beat jump back by 16 while playing is not a loop
    for (std::uint32_t b = 1; b <= 16; ++b)
        beatJump.beat(b, false);
    for (std::uint32_t b = 1; b <= 5; ++b) // where a take armed after the jump waited for beat 1
        beatJump.beat(b, false);
    CHECK(beatJump.length() == 0);

    prolink::LoopTracker twoJumps; // two jumps back to different beats are not a loop
    for (std::uint32_t b = 1; b <= 16; ++b)
        twoJumps.beat(b, false);
    for (std::uint32_t b = 1; b <= 16; ++b)
        twoJumps.beat(b, false);
    twoJumps.beat(9, false);
    CHECK(twoJumps.length() == 0);

    prolink::LoopTracker three; // a loop of 3 needs two rounds the same
    for (std::uint32_t b = 10; b <= 12; ++b)
        three.beat(b, true);
    for (int round = 0; round < 3; ++round)
        for (std::uint32_t b = 10; b <= 12; ++b)
            three.beat(b, true);
    CHECK(three.length() == 3 && three.first() == 10);

    prolink::LoopTracker jump; // a jump back is not a loop
    for (std::uint32_t b = 100; b <= 110; ++b)
        jump.beat(b, false);
    jump.beat(20, false);
    CHECK(jump.length() == 0);
}

// Beats that come 0, 3 or 6 ms late, as a CDJ-2000NXS2 master's do: their time stays on the earliest.
void lateBeats()
{
    prolink::Players table;
    const prolink::Address a2{127, 0, 0, 2};
    Deck d;
    table.status(*prolink::parseStatus(status(d)), a2, 0);
    const auto& p = table.snapshot().players[2];
    const double interval = 60000.0 / 128;
    const double lateness[] = {0, 3.2, 6.4, 6.4, 3.2, 0, 6.4, 3.2, 6.4, 6.4, 0, 3.2};
    double worst = 0;
    for (int n = 0; n < 240; ++n)
    {
        const double on = 1000 + n * interval;
        table.beat(*prolink::parseBeat(beat(2, n % 4 + 1, 12800)), a2, on + lateness[n % 12]);
        if (n >= 12)
            worst = std::max(worst, p.beatMs - on);
    }
    CHECK(worst >= 0 && worst < 2.5); // 6.4 ms as they come
    // A seek: the beats start over from the next one.
    const double seek = 1000 + 240 * interval + 100;
    table.beat(*prolink::parseBeat(beat(2, 1, 12800)), a2, seek);
    CHECK(near(p.beatMs, seek));
    // A new track (another id, or the same id from another slot), or a start from a stop, whose first beat falls
    // 15 ms late: the beats start over from it, its status before it or just after, counted in the new track.
    double on = seek;
    for (const int change : {0, 1, 2})
        for (const bool statusFirst : {true, false})
        {
            d.beat = 102;
            d.barBeat = 2;
            table.status(*prolink::parseStatus(status(d)), a2, on + interval - 2);
            table.beat(*prolink::parseBeat(beat(2, 2, 12800)), a2, on += interval);
            CHECK(p.beatTrack == 102);
            if (change == 0)
                ++d.rbid;
            else if (change == 1)
                d.slot = d.slot == 3 ? 2 : 3;
            else
            {
                d.playing = false;
                d.state = 5;
                table.status(*prolink::parseStatus(status(d)), a2, on + 100);
                d.playing = true;
                d.state = 3;
            }
            const double first = on + interval + 15;
            d.beat = 3;
            d.barBeat = 3;
            if (statusFirst)
                table.status(*prolink::parseStatus(status(d)), a2, first - 5);
            table.beat(*prolink::parseBeat(beat(2, 3, 12800)), a2, first);
            if (! statusFirst)
                table.status(*prolink::parseStatus(status(d)), a2, first + 3);
            CHECK(near(p.beatMs, first) && p.beatTrack == 3 && p.beatBar == 3);
            CHECK(p.track() == (std::uint64_t{2} << 40 | static_cast<std::uint64_t>(d.slot) << 32 | d.rbid));
            table.beat(*prolink::parseBeat(beat(2, 4, 12800)), a2, on = first + interval);
            table.beat(*prolink::parseBeat(beat(2, 1, 12800)), a2, on += interval);
        }
    // A start from a stop on the beat it stopped at, within a quarter beat: a beat of its own, not a repeat, its
    // status before it or just after
    for (const bool statusFirst : {true, false})
    {
        table.beat(*prolink::parseBeat(beat(2, 2, 12800)), a2, on += interval);
        d.playing = false;
        d.state = 5;
        table.status(*prolink::parseStatus(status(d)), a2, on + 10);
        d.playing = true;
        d.state = 3;
        if (statusFirst)
            table.status(*prolink::parseStatus(status(d)), a2, on + 40);
        table.beat(*prolink::parseBeat(beat(2, 2, 12800)), a2, on + 50);
        if (! statusFirst)
            table.status(*prolink::parseStatus(status(d)), a2, on + 53);
        CHECK(near(p.beatMs, on + 50));
        on += 50;
    }
}

void players()
{
    prolink::Players table;
    const prolink::Address a2{127, 0, 0, 2}, a3{127, 0, 0, 3}, own{127, 0, 0, 46};
    const auto k2 = prolink::makeKeepalive("CDJ-2000NXS2", 2, a2, {}, 2);
    table.keepalive(*prolink::parseKeepalive(k2), a2, 0);
    CHECK(table.count() == 1 && ! table.snapshot().players[2].hasStatus);

    Deck d;
    d.master = true;
    table.status(*prolink::parseStatus(status(d)), a2, 100);
    const auto& p = table.snapshot().players[2];
    CHECK(p.present && p.hasStatus && p.playing && p.master && p.onAir && ! p.sync);
    CHECK(near(p.tempo, 128.0) && p.beat == 133 && p.barBeat == 1 && ! p.looping);

    table.beat(*prolink::parseBeat(beat(2, 2, 12800)), a2, 150);
    CHECK(table.snapshot().players[2].barBeat == 2);
    // The beat packet came before the status of its beat: the status's beat and one.
    CHECK(near(p.beatMs, 150) && p.beatBar == 2 && p.beatTrack == 134);
    d.beat = 134;
    d.barBeat = 2;
    table.status(*prolink::parseStatus(status(d)), a2, 160);
    table.beat(*prolink::parseBeat(beat(2, 3, 12800)), a2, 620);
    CHECK(p.beatTrack == 135);
    d.beat = 135;
    d.barBeat = 3;
    table.status(*prolink::parseStatus(status(d)), a2, 630);
    table.beat(*prolink::parseBeat(beat(2, 3, 12800)), a2, 640); // the same beat again: a repeat
    CHECK(p.beatTrack == 135 && near(p.beatMs, 620 - 1.25 * (1 - prolink::kLaterBeat))); // 1.25 ms late
    table.beat(*prolink::parseBeat(beat(2, 1, 12800)), a2, 650);                         // a jump: not known
    CHECK(p.beatTrack == 0 && near(p.beatMs, 650));
    d.barBeat = 1;

    // A loop of 4, as Deckbench's deck in a loop reports it: play state 4 and its beat going round.
    d.state = prolink::kLooping;
    double t = 200;
    for (int round = 0; round < 2; ++round)
        for (std::uint32_t b = 129; b <= 132; ++b)
        {
            d.beat = b;
            table.status(*prolink::parseStatus(status(d)), a2, t += 100);
        }
    CHECK(table.snapshot().players[2].looping);
    CHECK(table.snapshot().players[2].loopBeats == 4 && table.snapshot().players[2].loopFirst == 129);
    // Its end just after a beat: the status counts beat 133 for a moment, and the beats that come are in the loop
    d.beat = 133;
    d.barBeat = 1;
    table.status(*prolink::parseStatus(status(d)), a2, t += 100);
    table.beat(*prolink::parseBeat(beat(2, 1, 12800)), a2, t += 10);
    CHECK(p.loopBeats == 4 && p.beatTrack == 129);
    table.beat(*prolink::parseBeat(beat(2, 2, 12800)), a2, t += 469);
    CHECK(p.beatTrack == 130);
    // Cut to a beat or less it stays on one beat: the loop known before is not the one it plays
    d.beat = 129;
    for (int i = 0; i < 6; ++i)
        table.status(*prolink::parseStatus(status(d)), a2, t += 100);
    CHECK(p.loopBeats == 4);
    for (int i = 0; i < 4; ++i)
        table.status(*prolink::parseStatus(status(d)), a2, t += 100);
    CHECK(p.looping && p.loopBeats == 0 && p.loopFirst == 0);
    // A loop of 2 on the bar's last beats: its count goes back from 4 to 3
    for (int round = 0; round < 3; ++round)
        for (std::uint32_t b = 131; b <= 132; ++b)
        {
            d.beat = b;
            d.barBeat = static_cast<int>(b - 129) + 1;
            table.status(*prolink::parseStatus(status(d)), a2, t += 100);
        }
    CHECK(p.loopBeats == 2 && p.loopFirst == 131);
    table.beat(*prolink::parseBeat(beat(2, 3, 12800)), a2, t += 469);
    CHECK(p.beatTrack == 131);
    table.beat(*prolink::parseBeat(beat(2, 4, 12800)), a2, t += 469);
    CHECK(p.beatTrack == 132);
    table.beat(*prolink::parseBeat(beat(2, 2, 12800)), a2, t += 469); // not one of its beats
    CHECK(p.beatTrack == 0);
    d.beat = 129;
    d.barBeat = 1;
    // A player in a loop from its track's first beat, as a CDJ-2000NXS2 was seen: the loop's state, its play flag
    // cleared.
    d.playing = false;
    table.status(*prolink::parseStatus(status(d)), a2, t += 100);
    CHECK(table.snapshot().players[2].playing);
    d.playing = true;

    // Numbers: 7 is free until another device announces it. Rephrase's own address does not count.
    CHECK(! table.numberInUse(7, own, t));
    const auto k7 = prolink::makeKeepalive("deckbench", 7, a3, {}, 2);
    table.keepalive(*prolink::parseKeepalive(k7), a3, t);
    CHECK(table.numberInUse(7, own, t));
    CHECK(! table.numberInUse(7, a3, t));
    table.expire(t);
    CHECK(table.snapshot().devices == 1);

    // Gone after 5 s of silence.
    table.expire(t + prolink::kGoneMs + 1);
    CHECK(table.count() == 0 && ! table.numberInUse(7, own, t + prolink::kGoneMs + 1));
}
} // namespace

int main()
{
    keepalives();
    statuses();
    loops();
    players();
    lateBeats();
    std::printf(failures == 0 ? "link tests: ok\n" : "link tests: %d failed\n", failures);
    return failures == 0 ? 0 : 1;
}
